# Object

`hirsel.ai/object@1` inspects ELF and Mach-O from immutable `Bytes` and
recognizes Unix archives through `hirsel.ai/archive@1`. It needs no grants.
The minimum Hirsel version is 0.6.0.

## Read an object

Bind the package with `hirsel add hirsel.ai/object@1 --as obj`. The top-level
module is available as `obj`. Other modules are `obj.elf` and `obj.macho`.
The API descriptions below use module names.

`object.sniff(input)` recognizes a prefix. It returns `Unknown` for ambiguous
or incomplete signatures. Pass the complete file to a parser to validate the
ranges it uses. Parsers return `Result[T, object.Error]`. Lookups use
`Option` for absence.

```hirsel
fn code(input: Bytes) -> Result[Option[Bytes], obj.Error] {
    let limits = obj.default_limits()
    let Some(s) = obj.elf.find_section(input, ".text", limits)? else {
        return Ok(None())
    }
    Ok(Some(obj.elf.section_data(input, s)?))
}
```

Keep headers and member records with the input that produced them. Data
accessors check their ranges again and return owned bytes. Names decoded as
`String` must be UTF-8. Treat archive paths as untrusted text.

### ELF

Both ELF32 and ELF64 work in either byte order. `elf.parse_header(input, limits)`
resolves extended section and program counts and the section name index.
`parse_sections` and `parse_segments` return records in file order. Section
zero stays at index zero. `section_name(input, section, limits)` resolves the
name through the section string table. `SHT_NOBITS` has no file data.

For repeated reads, `elf.section_table(input, limits)` checks the ELF header,
section ranges and section-name table once. The result owns the section
headers and borrows the string table. Use `elf.file_header(table)` for the
resolved file header and `elf.section_headers(table)` for a read-only view
in file order. `elf.section_name_view(table, index)` checks the index and
decodes only that name as UTF-8. Each lookup has its own string budget.
Clone individual names that need to outlive the table.

```hirsel
fn names(input: Bytes) -> Result[List[String], obj.Error] {
    let table = obj.elf.section_table(input, obj.default_limits())?
    let mut out: List[String] = list.new()
    for s in obj.elf.section_headers(table) {
        let name = obj.elf.section_name_view(table, s.index)?
        list.push(mut out, clone(name))
    }
    Ok(take out)
}
```

* `parse_symbols(input, symtab, strtab, limits)` accepts `SHT_SYMTAB` and
  `SHT_DYNSYM`. Select the string table at `sections[symtab.link]` after
  checking the index. Extended indices use the linked `SHT_SYMTAB_SHNDX`.
* `visit_symbols(input, symtab, strtab, limits, mut state, visit)` applies
  the same checks and calls `visit(mut state, symbol)` in file order, including
  symbol zero. Each `SymbolView` borrows its name. Call `own_symbol(symbol)`
  to retain an individual record. Use `symbol_view(symbol)` to pass an owned
  record to the same visitor. If a later record fails, the visitor has already
  seen the valid prefix. Use the accumulated result only on success.
* `parse_relocations(input, section, limits)` decodes standard REL and RELA
  records. Only RELA carries a signed addend. Architecture-specific relocation
  application is outside this library.
* `parse_dynamic(input, section, limits)` stops at `DT_NULL` and resolves
  `DT_NEEDED`, `DT_SONAME`, `DT_RPATH` and `DT_RUNPATH`. For sectionless
  executables `needed_libraries(input, limits)` maps the dynamic string table
  through a file-backed load segment.
* `parse_notes(input, section, limits)` retains binary descriptors.
  `build_id(input, limits)` finds a GNU build ID in note sections or, when
  those are absent, in a note segment.

### Mach-O

`macho.parse_fat(input, limits)` checks the universal directory, alignment,
unique architectures and disjoint slices in both byte orders and both offset
widths. It preserves directory order. Pass `arch_data(input, arch)` to
`object.sniff` and then to the appropriate parser. The thin Mach-O reader
supports 64-bit images. It reports `UnsupportedClass` for 32-bit images.

`macho.inspect(input, limits)` returns the header, load commands, segments
with nested sections, dylib records, search paths, UUID, build versions
and symbol-table metadata in one walk. Unknown commands retain their file
offset and size. For individual queries use `parse_header`,
`parse_load_commands`, `parse_segments`, `dylib_imports`, `rpaths`, `uuid`,
`build_versions` or `parse_symbols`. Dylib records retain their command tag.
Exclude `LC_ID_DYLIB` when listing dependencies. Use
`find_section(input, "__TEXT", "__text", limits)` and
`section_data(input, section)` for code. Zero-fill sections return empty bytes.

### Unix archives

When `obj.sniff(input)` returns `Ar`, use the
[archive package](https://github.com/hirsel-lang/archive) directly.
`archive.ar.directory(input, caps, name_bytes)` lists file spans, GNU tables,
BSD indexes and external references. Pass a file span to
`archive.ar.member_data(input, span)` and inspect the borrowed bytes with
`obj.sniff`. Thin members have no inline data.

## Bounds

Each call uses the supplied `object.Limits`. Defaults allow 131072 sections,
65536 segments or fat slices, 1048576 symbols or other table records,
16384 load commands and 16 MiB of string
data. Symbol limits also apply to relocations, dynamic entries and notes.
String limits bound string tables and cumulative decoded names within each
walk. Lower them for smaller workloads. Input and returned binary payloads
must fit the caller's memory budget. Sections that share file
bytes are refused with `InvalidOffset`. Parsing inspects structure and does
not certify that a loader will accept an image.

## Verification

```sh
hirsel check .
hirsel test . --test-timeout 180 --grant ReadOnlyDir=suite --fixture suite=suite
hirsel pack . -o /tmp/object-1.0.0.hpkg
```

The laws construct little- and big-endian records and corrupt individual
fields. Additional fixtures in `fixtures.hirsel` were generated on x86-64
Linux from the following inputs.

```sh
printf '.text\n.globl sample\nsample:\n.byte 42\n' | as -o sample.o
printf '.text\n.globl _sample\n_sample:\n.byte 42\n' |
  clang -target arm64-apple-macos11 -x assembler -c -o apple.o -
printf 'odd' > first.o
printf 'even' > quite-a-long-name.o
ar rcD example.a first.o quite-a-long-name.o
ar rcDT thin.a first.o quite-a-long-name.o
```

`go_debug_elf_files` and `go_debug_macho_files` read Go's debug/elf and
debug/macho testdata at 203c30e5, vendored unchanged in `suite/go-debug`,
against Go's own tables in `go_debug_tables.hirsel`. They cover all 7 ELF
`fileTests` rows, both symbol goldens, `TestDynValue`, `TestIssue10996`,
`TestOpenEmptyFile`, `TestNewFileShortReader`, all 8 Mach-O `fileTests` rows,
`TestOpenFat`, `TestOpenFatFailure`, `TestOpenBadDysymCmd` and
`TestOpenFailure`. Two kinds of row are checked as refusals: the three 32-bit
Mach-O rows must refuse with `UnsupportedClass`, and `libtiffxx.so_`'s
dynamic symbols name section 15 of 14, so they must refuse with
`InvalidIndex`. The following are skipped:

* Go's `Size` of an `SHF_COMPRESSED` section is the inflated size. This
  reader does not inflate, so `size` is compared with Go's `FileSize`.
* Symbol `Version` and `Library` come from `.gnu.version`, which is not
  decoded.
* The 20 ELF `relocationTests` (`TestDWARFRelocations`), `TestCompressedDWARF`,
  `TestCompressedSection`, `TestIssue59208` and `TestOpenSplitDWARF` test
  DWARF and decompression. Relocation application is outside this library.
* `TestNoSectionOverlaps` needs the Go toolchain's own binary.
  `TestLargeNumberOfSections` and `TestLargeNumberOfSegments` run gcc and ld
  at test time. The extended-count rule is covered synthetically in
  `elf_laws.hirsel`.
* `TestNobitsSection` expects a reader over zero fill. `section_data` returns
  no bytes for `SHT_NOBITS`.
* `TestNames`, `TestRelocTypeString` and `TestTypeString` test Go's
  stringers.
* The Mach-O relocation tables of two objects. Mach-O relocations are not
  decoded.

`llvm_readobj_files` compares sections, symbols, relocations and segments
with the text LLVM 21.1.8's `llvm-readobj` printed for each file in
`suite/fixtures/llvm`: relocatable objects for 18 ELF targets, a linked ELF library,
Mach-O objects for arm64 and x86-64, a linked dylib and its dSYM. The two
gzip files hold the dylib and the dSYM.

```sh
clang -Os -ffreestanding -fno-ident -fno-addrsig -fno-asynchronous-unwind-tables \
  -c sample.c --target=TARGET-unknown-linux-gnu
ld.lld -shared --build-id=sha1 -soname libsample.so.1 -rpath /opt/lib \
  -z separate-code sample.pic.o -o libsample.so
clang -Os -ffreestanding -c sample.c --target=arm64-apple-macos13
ld64.lld -arch arm64 -platform_version macos 13.0 14.2 -dylib \
  -install_name @rpath/libapp.dylib -current_version 3.2.1 \
  -compatibility_version 2.0 -rpath @loader_path/lib -rpath /opt/lib app.m.o \
  libplain.dylib -weak_library libweak.dylib -reexport_library libreexport.dylib
dsymutil --flat libapp.dylib -o libapp.dSYM
llvm-readobj --sections --symbols --relocations --expand-relocs --program-headers
llvm-readobj --sections --symbols --macho-segment --needed-libs
```

`damaged_files` cuts five of these objects at every byte and writes boundary
values over every aligned word in the first 4 KiB of six. `steps_follow_size`
bounds the steps each parser takes as its tables grow. No sample covers
compressed sections, a dylib loaded lazily or upward, or a 32-bit Mach-O file.

See [NOTICES.md](NOTICES.md) for reference revisions and licenses.

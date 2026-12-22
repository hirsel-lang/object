extern int puts(const char *);
extern int outside[4];
static int counter = 7;
int zeroed[64];
const char *names[2] = {"alpha", "beta"};
__attribute__((weak)) int weak_fn(int x) { return x + counter; }
__attribute__((visibility("hidden"))) int hidden_fn(int x) { return x - outside[2]; }
int entry(int x) {
    counter += hidden_fn(x);
    puts(names[x & 1]);
    return weak_fn(zeroed[x & 63]);
}

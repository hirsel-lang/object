extern int from_weak(void) __attribute__((weak_import)); extern int from_plain(void);
int data[3] = {1, 2, 3}; int zero[9];
int api(int i) { return from_plain() + from_weak() + data[i] + zero[i]; }

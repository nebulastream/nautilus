// An inline function that needs an initializer of the program, which NautilusAotCopy.cmake does not copy.
int startValue();
int startsWithProgram = startValue();
inline int initialized() {
	return startsWithProgram;
}
int (*used)() = &initialized;

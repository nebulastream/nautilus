// Stands for an emitted object: it calls an inline function of Generator.cpp.
int initialized();
int kernel();
int kernel() {
	return initialized();
}

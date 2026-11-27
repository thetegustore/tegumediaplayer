// A DLL that the dependent test plugin imports, which goes beside that plugin in its folder and
// nowhere else

extern "C" __declspec(dllexport) const char* tegu_test_dependency_text() {
	return "from the dependency";
}

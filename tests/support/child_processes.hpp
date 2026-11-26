#pragma once

#include <windows.h>
#include <tlhelp32.h>

namespace tegu::test {

// How many processes the test process started that still run, such as plugin processes. Count at
// the points a test checks, not in a polling loop: snapshots every few milliseconds slow plugin
// processes enough that their heartbeats come late.
inline int running_child_processes() {
	HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snapshot == INVALID_HANDLE_VALUE)
		return -1;
	int count = 0;
	PROCESSENTRY32W entry = {sizeof(entry)};
	for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) {
		if (entry.th32ParentProcessID == GetCurrentProcessId())
			count++;
	}
	CloseHandle(snapshot);
	return count;
}

}

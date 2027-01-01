// Runs the console tests for the BetterCheats code that has no game types. Each test file
// exposes one Run function that prints its failures and returns non-zero when a check failed.
// The exit code is non-zero when any file fails.

#include <cstdio>

int RunActiveProfileTest();
int RunBuildingIdsTest();
int RunCdoRetryTest();
int RunCheatMathTest();
int RunLiveScanTest();
int RunModuleInterfaceTest();
int RunModuleSetupTest();
int RunHandoverPureTest();
int RunHandoverRuntimeTest();
int RunHandoverAdaptersTest();
int RunMovementImportTest();
int RunWeaponsImportTest();
int RunServerProtocolTest();
int RunSessionStoreTest();
int RunOldValuesTest();
int RunImportRecordTest();
int RunWorstFrameTest();
int RunSlicedScanTest();

int main()
{
	struct Test
	{
		const char* name;
		int (*run)();
	};
	const Test tests[] = {
		{ "active_profile_test", &RunActiveProfileTest },
		{ "building_ids_test", &RunBuildingIdsTest },
		{ "cdo_retry_test", &RunCdoRetryTest },
		{ "cheat_math_test", &RunCheatMathTest },
		{ "handover_pure_test", &RunHandoverPureTest },
		{ "handover_runtime_test", &RunHandoverRuntimeTest },
		{ "handover_adapters_test", &RunHandoverAdaptersTest },
		{ "live_scan_test", &RunLiveScanTest },
		{ "module_interface_test", &RunModuleInterfaceTest },
		{ "module_setup_test", &RunModuleSetupTest },
		{ "movement_import_test", &RunMovementImportTest },
		{ "server_protocol_test", &RunServerProtocolTest },
		{ "session_store_test", &RunSessionStoreTest },
		{ "old_values_test", &RunOldValuesTest },
		{ "import_record_test", &RunImportRecordTest },
		{ "weapons_import_test", &RunWeaponsImportTest },
		{ "worst_frame_test", &RunWorstFrameTest },
		{ "sliced_scan_test", &RunSlicedScanTest },
	};

	int failedFiles = 0;
	for (const Test& t : tests)
	{
		std::printf("== %s\n", t.name);
		if (t.run() != 0) ++failedFiles;
	}

	std::printf("test files: %zu, failed: %d\n", sizeof(tests) / sizeof(tests[0]), failedFiles);
	return failedFiles == 0 ? 0 : 1;
}

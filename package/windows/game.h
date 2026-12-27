// What is special about this game in play.exe: pc/play.cpp of https://github.com/Polarrrris/PortMaster-Ports
static const wchar_t TITLE[] = L"GTA: San Andreas", DISC[] = L"GTA: San Andreas, American version 3.00 (SLUS-20946)";
static const char DISC_ID[] = "SLUS_209.46";
static const uint64_t FILES_MB = 5430;
static const wchar_t *const NEEDS[] = { L"data/gta.dat", L"models/gta3.img" };
static const std::vector<std::wstring> IMPORT = {};
static fs::path saves() { return gFolder / (fromDisc() ? L"saves-ps2" : L"saves"); }
static bool
prepare()	// the PlayStation 2 version has its own settings and saves: its scripts can't go on with those of the PC version
{
	std::error_code e;
	fs::create_directories(saves(), e);
	return addSettings(saves() / L"sa.ini", L"sa.ini.default", "[Display]", fromDisc() ? "PS2Graphics=1\nPS2ColourTone=1\nPS2Colours16Bit=1\n" : "");
}
static HANDLE
play()
{
	SetEnvironmentVariableW(L"GTASA_USER_DIR", saves().c_str());
	SetEnvironmentVariableW(L"GTASA_RENDERER", L"vulkan");
	SetEnvironmentVariableW(L"GTASA_PORT_SELECT", L"skip");
	SetEnvironmentVariableW(L"GTASA_PORT_NO_MESSAGE_BOX", L"1");
	return start(L"gta_sa.exe", { L"--data", (gFolder / L"game").wstring() }, L"log.txt");
}

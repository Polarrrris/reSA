// The front end's menu screens. The unit holds no code, only this table, as Android's Menus.cpp (the DWARF puts it at
// Menus.cpp:34). PC's screens aren't Android's (44 of them, and other entries), so the values are the original's
// .data at 8ce008.
#include "Menus.h"

// PC's table. Since #5680 it's one of two (Menus.h's aScreens points at the one in use): the PlayStation 2 menu
// style's is built from it (Frontend_PS2.cpp)
sMenuScreen aScreensPC[NUM_MENU_SCREENS] = {
    // 0
    {"FEP_STA",
     SCR_MAIN,
     3,
     {
         {MENUOPT_SCROLL_STATS, "FES_PLA", TI_OPTION, 0, 0, 57, 120, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SCROLL_STATS, "FES_MON", TI_OPTION, 0, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SCROLL_STATS, "FES_WEA", TI_OPTION, 0, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SCROLL_STATS, "FES_CRI", TI_OPTION, 0, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SCROLL_STATS, "FES_GAN", TI_OPTION, 0, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SCROLL_STATS, "FES_ACH", TI_OPTION, 0, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SCROLL_STATS, "FES_MIS", TI_OPTION, 0, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SCROLL_STATS, "FES_MSC", TI_OPTION, 0, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_MAIN, 0, 320, 380, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 1
    {"FEH_LOA",
     SCR_MAIN,
     1,
     {
         {MENUOPT_CHOOSE_NEWGAME, "FES_NGA", TI_ENTER, SCR_NEWGAME, 0, 80, 150, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_JUMP, "FES_LOA", TI_ENTER, SCR_LOADGAME, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_JUMP, "FES_DEL", TI_ENTER, SCR_DELETEGAME, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, 0, 0, 490, 380, {MENU_ALIGN_LEFT, 0}},
     }},
    // 2
    {"FEH_BRI",
     SCR_MAIN,
     4,
     {
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_MAIN, 0, 57, 410, {MENU_ALIGN_LEFT, 0}},
     }},
    // 3
    {"FEH_AUD",
     SCR_OPTIONS,
     1,
     {
         {MENUOPT_SLIDER_MUSICVOLUME, "FEA_MUS", TI_OPTION, SCR_AUDIO, 0, 57, 100, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SLIDER_SFXVOLUME, "FEA_SFX", TI_OPTION, SCR_AUDIO, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_BASS, "FEA_BAS", TI_OPTION, SCR_AUDIO, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_AUTO_RETUNE, "FEA_ART", TI_OPTION, SCR_AUDIO, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_JUMP, "FEA_TIT", TI_ENTER, SCR_AUDIO_MP3, 0, 320, 225, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_CHANNEL, "FEA_RSS", TI_OPTION, SCR_AUDIO, 0, 57, 260, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_JUMP, "FET_DEF", TI_ENTER, SCR_DEFAULT_AUDIO, 0, 320, 367, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_MAIN, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 4: Display Setup. PC's rows, less Advanced, which is the Options page's Graphics (27) here. (sa_modern's #5683
    // has its settings on five pages instead, which are the PlayStation 2 menu style's here: Frontend_PS2.cpp)
    {"FEH_DIS",
     SCR_OPTIONS,
     2,
     {
         {MENUOPT_SLIDER_BRIGHTNESS, "FED_BRI", TI_OPTION, SCR_DISPLAY, 0, 57, 127, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_LEGEND, "MAP_LEG", TI_OPTION, SCR_DISPLAY, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_RADAR_MODE, "FED_RDR", TI_OPTION, SCR_DISPLAY, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_HUD_MODE, "FED_HUD", TI_OPTION, SCR_DISPLAY, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_SUBTITLES, "FED_SUB", TI_OPTION, SCR_DISPLAY, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_GALLERY, "FED_GLS", TI_OPTION, SCR_DISPLAY, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_JUMP, "FET_DEF", TI_ENTER, SCR_DEFAULT_DISPLAY, 0, 320, 337, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_OPTIONS, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 5
    {"FEH_MAP",
     SCR_MAIN,
     2,
     {
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_MAIN, 0, 57, 410, {MENU_ALIGN_LEFT, 0}},
     }},
    // 6
    {"FES_NGA",
     SCR_GAME,
     0,
     {
         {MENU_SUBTITLE, "FESZ_QR", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_NO, "FEM_NO", TI_ENTER, SCR_GAME, 0, 320, 215, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_NEWGAME, "FEM_YES", TI_ENTER, SCR_NEWGAME, 0, 320, 240, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 7
    {"FES_NGA",
     SCR_GAME,
     0,
     {
         {MENU_SUBTITLE, "FEN_NGS", TI_STRING, 0, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_JUMP, "FEN_NGX", TI_ENTER, SCR_NEWGAME, 0, 320, 150, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_CHOOSE_MISSIONPACK, "FEN_MPX", TI_MPACK, 0, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_CHOOSE_MISSIONPACK, "FEN_MPX", TI_MPACK, 0, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_CHOOSE_MISSIONPACK, "FEN_MPX", TI_MPACK, 0, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_CHOOSE_MISSIONPACK, "FEN_MPX", TI_MPACK, 0, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_CHOOSE_MISSIONPACK, "FEN_MPX", TI_MPACK, 0, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_CHOOSE_MISSIONPACK, "FEN_MPX", TI_MPACK, 0, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_CHOOSE_MISSIONPACK, "FEN_MPX", TI_MPACK, 0, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_CHOOSE_MISSIONPACK, "FEN_MPX", TI_MPACK, 0, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_CHOOSE_MISSIONPACK, "FEN_MPX", TI_MPACK, 0, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_CHOOSE_MISSIONPACK, "FEN_MPX", TI_MPACK, 0, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 8
    {"FES_LMI",
     SCR_GAME,
     0,
     {
         {MENU_SUBTITLE, "FESZ_QM", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_NO, "FEM_NO", TI_ENTER, SCR_GAME, 0, 320, 215, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_LOAD_MISSION, "FEM_YES", TI_ENTER, 0, 0, 320, 240, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 9
    {"FET_LG",
     SCR_GAME,
     1,
     {
         {MENU_SUBTITLE, "FES_SEL", TI_STRING, 0, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTGAMESLOT, "FEM_SL1", TI_SLOT1, 0, 0, 80, 150, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTGAMESLOT, "FEM_SL2", TI_SLOT2, 0, 0, 80, 170, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTGAMESLOT, "FEM_SL3", TI_SLOT3, 0, 0, 80, 190, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTGAMESLOT, "FEM_SL4", TI_SLOT4, 0, 0, 80, 210, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTGAMESLOT, "FEM_SL5", TI_SLOT5, 0, 0, 80, 230, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTGAMESLOT, "FEM_SL6", TI_SLOT6, 0, 0, 80, 250, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTGAMESLOT, "FEM_SL7", TI_SLOT7, 0, 0, 80, 270, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTGAMESLOT, "FEM_SL8", TI_SLOT8, 0, 0, 80, 290, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, 0, 0, 490, 380, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 10
    {"FES_DEL",
     SCR_GAME,
     2,
     {
         {MENU_SUBTITLE, "FES_SED", TI_STRING, 0, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTGAMESLOT, "FEM_SL1", TI_SLOT1, 0, 0, 80, 150, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTGAMESLOT, "FEM_SL2", TI_SLOT2, 0, 0, 80, 170, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTGAMESLOT, "FEM_SL3", TI_SLOT3, 0, 0, 80, 190, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTGAMESLOT, "FEM_SL4", TI_SLOT4, 0, 0, 80, 210, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTGAMESLOT, "FEM_SL5", TI_SLOT5, 0, 0, 80, 230, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTGAMESLOT, "FEM_SL6", TI_SLOT6, 0, 0, 80, 250, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTGAMESLOT, "FEM_SL7", TI_SLOT7, 0, 0, 80, 270, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTGAMESLOT, "FEM_SL8", TI_SLOT8, 0, 0, 80, 290, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, 0, 0, 490, 380, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 11
    {"FET_LG",
     SCR_LOADGAME,
     0,
     {
         {MENU_SUBTITLE, "FESZ_QL", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_NO, "FEM_NO", TI_ENTER, SCR_LOADGAME, 0, 320, 215, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_YES, "FEM_YES", TI_ENTER, SCR_LOAD_WARNING, 0, 320, 240, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 12
    {"FES_DEL",
     SCR_DELETEGAME,
     0,
     {
         {MENU_SUBTITLE, "FESZ_QD", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_NO, "FEM_NO", TI_ENTER, SCR_DELETEGAME, 0, 320, 215, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_YES, "FEM_YES", TI_ENTER, SCR_DELETE_WARNING, 0, 320, 240, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 13
    {"FET_LG",
     SCR_LOADGAME,
     0},
    // 14
    {"FES_DEL",
     SCR_DELETEGAME,
     0},
    // 15
    {"FES_DEL",
     SCR_GAME,
     0,
     {
         {MENU_SUBTITLE, "FES_DSC", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_JUMP, "FEM_OK", TI_ENTER, SCR_GAME, 0, 320, 240, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 16
    {"FET_SG",
     -1,
     0,
     {
         {MENU_SUBTITLE, "FES_SES", TI_STRING, 0, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTSAVESLOT, "FEM_SL1", TI_SLOT1, SCR_SAVEGAMEPROCEED, 0, 80, 150, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTSAVESLOT, "FEM_SL2", TI_SLOT2, SCR_SAVEGAMEPROCEED, 0, 80, 170, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTSAVESLOT, "FEM_SL3", TI_SLOT3, SCR_SAVEGAMEPROCEED, 0, 80, 190, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTSAVESLOT, "FEM_SL4", TI_SLOT4, SCR_SAVEGAMEPROCEED, 0, 80, 210, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTSAVESLOT, "FEM_SL5", TI_SLOT5, SCR_SAVEGAMEPROCEED, 0, 80, 230, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTSAVESLOT, "FEM_SL6", TI_SLOT6, SCR_SAVEGAMEPROCEED, 0, 80, 250, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTSAVESLOT, "FEM_SL7", TI_SLOT7, SCR_SAVEGAMEPROCEED, 0, 80, 270, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SELECTSAVESLOT, "FEM_SL8", TI_SLOT8, SCR_SAVEGAMEPROCEED, 0, 80, 290, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_LEAVESAFEHOUSE, "FESZ_CA", TI_ENTER, 0, 0, 470, 380, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 17
    {"FET_SG",
     SCR_SAVEGAMELIST,
     0,
     {
         {MENU_SUBTITLE, "FESZ_QZ", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_NO, "FEM_NO", TI_ENTER, SCR_SAVEGAMELIST, 0, 320, 215, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_YES, "FEM_YES", TI_ENTER, SCR_SAVE_WARNING_SCR, 0, 320, 240, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 18
    {"FET_SG",
     SCR_SAVEGAMELIST,
     0},
    // 19
    {"FET_SG",
     SCR_SAVEGAMELIST,
     0,
     {
         {MENU_SUBTITLE, "FES_SSC", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_RESUME, "FEM_OK", TI_ENTER, 0, 0, 320, 240, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 20
    {"FET_SG",
     SCR_MAIN,
     0,
     {
         {MENU_SUBTITLE, "", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_JUMP, "FEM_OK", TI_ENTER, 0, 0, 320, 270, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 21
    {"FET_LG",
     SCR_MAIN,
     0,
     {
         {MENU_SUBTITLE, "", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_JUMP, "FEM_OK", TI_ENTER, 0, 0, 320, 270, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 22
    {"FET_SG",
     SCR_GAME,
     0,
     {
         {MENU_SUBTITLE, "FES_CHE", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_JUMP, "FEM_OK", TI_ENTER, SCR_SAVEGAMELIST, 0, 320, 240, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 23: Display Setup's Restore Defaults, for its rows and Advanced's, as PC's (SetDisplayPageDefaults)
    {"FEH_DIS",
     SCR_DISPLAY,
     8,
     {
         {MENU_SUBTITLE, "FED_RDP", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_JUMP, "FEM_NO", TI_ENTER, SCR_DISPLAY, 0, 320, 215, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_DEFAULT, "FEM_YES", TI_ENTER, SCR_DISPLAY, 0, 320, 240, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 24
    {"FEH_AUD",
     SCR_AUDIO,
     6,
     {
         {MENU_SUBTITLE, "FED_RDP", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_JUMP, "FEM_NO", TI_ENTER, SCR_AUDIO, 0, 320, 215, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_DEFAULT, "FEM_YES", TI_ENTER, SCR_AUDIO, 0, 320, 240, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 25
    {"FET_CTL",
     SCR_CONTROLLER_CONFIG_PC,
     3,
     {
         {MENU_SUBTITLE, "FED_RDP", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_JUMP, "FEM_NO", TI_ENTER, SCR_CONTROLLER_CONFIG_PC, 0, 320, 215, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_DEFAULT, "FEM_YES", TI_ENTER, SCR_CONTROLLER_CONFIG_PC, 0, 320, 240, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 26
    {"FEA_TIT",
     SCR_AUDIO,
     4,
     {
         {MENU_SUBTITLE, "FEA_SUB", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_PLAY_MODE, "FEA_MPM", TI_OPTION, SCR_AUDIO_MP3, 0, 57, 190, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_MP3_MEDIA_SCAN, "FEA_AMS", TI_OPTION, SCR_AUDIO_MP3, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SCAN, "FEA_SCN", TI_ENTER, SCR_AUDIO_MP3, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_AUDIO, 0, 320, 360, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 27: Options > Graphics, PC's Display Setup > Advanced (the user's request, 2026-12-25): PC's rows in PC's order,
    // with Vertical Sync in the Widescreen row's place (#5554: widescreen is always on) and Frame Rate in the Frame
    // Limiter's (FrameSteps.h). Not PC's: Monitor, Smooth Gradients (#5614) and PS2 Graphics (55) after Resolution, and
    // Restore Defaults (48). Twelve entries, so the rows are 26 apart (PC's are 30), from higher up, and Back is lower
    // than PC's 360
    {"FED_GFX",
     SCR_OPTIONS,
     3,
     {
         {MENUOPT_SLIDER_LOD, "FEM_LOD", TI_OPTION, SCR_DISPLAY_ADVANCED, 0, 57, 100, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_FRAME, "FED_FRR", TI_OPTION, SCR_DISPLAY_ADVANCED, 0, 57, 126, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_VSYNC, "FED_VSY", TI_OPTION, SCR_DISPLAY_ADVANCED, 0, 57, 152, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_FX_QUALITY, "FED_FXQ", TI_OPTION, SCR_DISPLAY_ADVANCED, 0, 57, 178, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_MIPMAP, "FED_MIP", TI_OPTION, SCR_DISPLAY_ADVANCED, 0, 57, 204, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ANTIALIASING, "FED_AAS", TI_OPTION, SCR_DISPLAY_ADVANCED, 0, 57, 230, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_RESOLUTION, "FED_RES", TI_OPTION, SCR_DISPLAY_ADVANCED, 0, 57, 256, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_DISPLAY_MONITOR, "FED_MON", TI_OPTION, SCR_DISPLAY_ADVANCED, 0, 57, 282, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_SMOOTH_GRADIENTS, "FED_SMG", TI_OPTION, SCR_DISPLAY_ADVANCED, 0, 57, 308, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_JUMP, "PS2_TIT", TI_ENTER, SCR_DISPLAY_PS2, 0, 57, 334, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_JUMP, "FET_DEF", TI_ENTER, SCR_DEFAULT_GRAPHICS, 0, 320, 366, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_OPTIONS, 0, 320, 392, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 28
    {"FEH_LAN",
     SCR_OPTIONS,
     5,
     {
         {MENUOPT_LANGUAGE_ENGLISH, "FEL_ENG", TI_ENTER, SCR_LANGUAGE, 0, 320, 132, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_LANGUAGE_SPANISH, "FEL_SPA", TI_ENTER, SCR_LANGUAGE, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_DISPLAY, 0, 490, 380, {MENU_ALIGN_LEFT, 0}},
     }},
    // 29
    {"FET_SG",
     SCR_GAME,
     0,
     {
         {MENU_SUBTITLE, "FED_LWR", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_JUMP, "FEC_OKK", TI_ENTER, SCR_SAVEGAMELIST, 0, 0, 0, {0, 0}},
     }},
    // 30
    {"FET_SG",
     SCR_SAVEGAMELIST,
     0,
     {
         {MENU_SUBTITLE, "FEC_SVU", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_JUMP, "FEC_OKK", TI_ENTER, SCR_SAVEGAMELIST, 0, 0, 0, {0, 0}},
     }},
    // 31
    {"FET_LG",
     SCR_SAVEGAMELIST,
     0,
     {
         {MENU_SUBTITLE, "FEC_SVU", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_NONE, "", TI_ENTER, 0, 0, 0, 0, {0, 0}},
     }},
    // 32
    {"FET_LG",
     SCR_GAME,
     0,
     {
         {MENU_SUBTITLE, "FEC_LUN", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_GAME, 0, 0, 0, {0, 0}},
     }},
    // 33: Options. PC's rows, and not PC's, Graphics and Other (the user's request, 2026-12-25)
    {"FET_OPT",
     SCR_MAIN,
     5,
     {
         {MENUOPT_JUMP, "FEO_CON", TI_ENTER, SCR_CONTROLLER_CONFIG_PC, 0, 210, 152, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_JUMP, "FEO_AUD", TI_ENTER, SCR_AUDIO, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_JUMP, "FEO_DIS", TI_ENTER, SCR_DISPLAY, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_JUMP, "FED_GFX", TI_ENTER, SCR_DISPLAY_ADVANCED, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_JUMP, "FED_BL4", TI_ENTER, SCR_DISPLAY_OTHER, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_JUMP, "FEH_LAN", TI_ENTER, SCR_LANGUAGE, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, 0, 0, 490, 380, {MENU_ALIGN_LEFT, 0}},
     }},
    // 34
    {"FEM_MM",
     -1,
     0,
     {
         {MENUOPT_JUMP, "FEP_STG", TI_ENTER, SCR_GAME, 0, 320, 170, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_JUMP, "FEP_OPT", TI_ENTER, SCR_OPTIONS, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_JUMP, "FEP_QUI", TI_ENTER, SCR_QUIT, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 35
    {"FET_QG",
     SCR_MAIN,
     6,
     {
         {MENU_SUBTITLE, "FEQ_SRE", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_NOSELECTED, "FEM_NO", TI_ENTER, SCR_MAIN, 0, 320, 215, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_QUITGAME, "FEM_YES", TI_ENTER, SCR_MAIN, 0, 320, 240, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 36
    {"FET_CTL",
     SCR_OPTIONS,
     0,
     {
         {MENUOPT_CONTROLMETHOD, "FEC_CFG", TI_OPTION, SCR_CONTROLLER_CONFIG_PC, 0, 57, 150, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_JUMP, "FEC_RED", TI_ENTER, SCR_REDEFINE_CHOICE, 0, 320, 195, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_JUMP_MOUSEJOYPAD, "FEC_CFG", TI_MOUSEJOYPAD, SCR_CONTROLLER_CONFIG_PC, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         // not PC's row: the pad's vibration (#5638; the user's choice, 2026-12-11), PC's own m_PrefsUseVibration.
         // Its label is PC's own FEC_VIB ("Vibration" in all five languages), which PC's texts keep from the
         // PlayStation 2's controller menu and PC's menus never show. Between the mouse/joypad settings and Restore
         // Defaults, in the gap PC leaves there; Restore Defaults and Back move down a row to keep PC's spacing
         {MENUOPT_ONOFF_VIBRATION, "FEC_VIB", TI_OPTION, SCR_CONTROLLER_CONFIG_PC, 0, 57, 255, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_JUMP, "FET_DEF", TI_ENTER, SCR_DEFAULT_CONTROLS, 0, 320, 300, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, 0, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 37
    {"FET_CTL",
     SCR_CONTROLLER_CONFIG_PC,
     1,
     {
         {MENUOPT_JUMP_CONTROLS_FOOT, "FET_CFT", TI_ENTER, SCR_CONTROLLER_REDEFINE, 0, 320, 190, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_JUMP_CONTROLS_CAR, "FET_CCR", TI_ENTER, SCR_CONTROLLER_REDEFINE, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_CONTROLLER_CONFIG_PC, 0, 320, 270, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 38
    {"FET_CTL",
     SCR_REDEFINE_CHOICE,
     0},
    // 39
    {"FEC_MOU",
     SCR_CONTROLLER_CONFIG_PC,
     2,
     {
         {MENUOPT_SLIDER_MS_SPD_HORIZONTAL, "FEC_MSH", TI_OPTION, SCR_CONTROLLER_MOUSESETTINGS, 0, 40, 130, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_MS_Y_INVERSION, "FEC_IVV", TI_OPTION, SCR_CONTROLLER_MOUSESETTINGS, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_MOUSE_STEERING, "FET_MST", TI_OPTION, SCR_CONTROLLER_MOUSESETTINGS, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_MOUSE_FLYING, "FET_MFL", TI_OPTION, SCR_CONTROLLER_MOUSESETTINGS, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, 0, 0, 320, 290, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 40
    {"FEJ_TIT",
     SCR_CONTROLLER_CONFIG_PC,
     2,
     {
         {MENUOPT_ONOFF_JOY_LEFT_X_INVERSION, "FEJ_INX", TI_OPTION, SCR_CONTROLLER_JOYPADSETTINGS, 0, 40, 130, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_JOY_LEFT_Y_INVERSION, "FEJ_INY", TI_OPTION, SCR_CONTROLLER_JOYPADSETTINGS, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_JOY_LEFT_AXIS_INVERSION, "FEJ_INA", TI_OPTION, SCR_CONTROLLER_JOYPADSETTINGS, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_JOY_RIGHT_X_INVERSION, "FEJ_RNX", TI_OPTION, SCR_CONTROLLER_JOYPADSETTINGS, 0, 40, 245, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_JOY_RIGHT_Y_INVERSION, "FEJ_RNY", TI_OPTION, SCR_CONTROLLER_JOYPADSETTINGS, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_JOY_RIGHT_AXIS_INVERSION, "FEJ_RNA", TI_OPTION, SCR_CONTROLLER_JOYPADSETTINGS, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, 0, 0, 320, 370, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 41
    {"FET_PAU",
     -1,
     0,
     {
         {MENUOPT_RESUME, "FEP_RES", TI_ENTER, 0, 0, 320, 140, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_JUMP, "FEH_SGA", TI_ENTER, SCR_GAME, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_JUMP, "FEH_MAP", TI_ENTER, SCR_MAP, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_JUMP, "FEP_STA", TI_ENTER, 0, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_JUMP, "FEH_BRI", TI_ENTER, SCR_BRIEF, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_JUMP, "FEP_OPT", TI_ENTER, SCR_OPTIONS, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_JUMP, "FEP_QUI", TI_ENTER, SCR_QUIT, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 42
    {"",
     0,
     0,
     {
         {MENUOPT_NONE, "", TI_ENTER, 0, 0, 0, 0, {0, 0}},
     }},
    // 43
    {"",
     0,
     0,
     {
         {MENUOPT_NONE, "", TI_ENTER, 0, 0, 0, 0, {0, 0}},
     }},
    // 44: the PlayStation 2 menu style's Controller page (#5680), in its own table only
    {""},
    // not PC's screens (#5683). Screen, Interface and HUD (45, 46, 51) and their Restore Defaults are reached in the
    // PlayStation 2 menu style only. 45: Display's Screen page: Advanced's Resolution,
    // Frame Rate (in its Frame Limiter's place) and Vertical Sync, and not PC's, the display the game opens on (sa.ini's [Display] Display, the
    // start-up window's choice) and Frame Pacing (#5588, sa.ini's only before). Its Restore Defaults is PC's Display
    // Setup's screen (23)
    {"FED_SCN",
     SCR_DISPLAY,
     0,
     {
         {MENUOPT_RESOLUTION, "FED_RES", TI_OPTION, SCR_DISPLAY_SCREEN, 0, 57, 127, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_DISPLAY_MONITOR, "FED_MON", TI_OPTION, SCR_DISPLAY_SCREEN, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_VSYNC, "FED_VSY", TI_OPTION, SCR_DISPLAY_SCREEN, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_FRAME, "FED_FRR", TI_OPTION, SCR_DISPLAY_SCREEN, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_FRAME_PACING, "FED_FPC", TI_OPTION, SCR_DISPLAY_SCREEN, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
#if !defined(__APPLE__)
         // Start-up Window (the user's request, 2026-12-15): Show or Skip the device selection window at the start, its
         // "Don't ask again" (sa.ini's SkipDeviceWindow). macOS has no window (one renderer), so no row there. Restore
         // Defaults 30 lower, below the sixth row
         {MENUOPT_STARTUP_WINDOW, "FED_SUW", TI_OPTION, SCR_DISPLAY_SCREEN, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_JUMP, "FET_DEF", TI_ENTER, SCR_DEFAULT_DISPLAY, 0, 320, 330, {MENU_ALIGN_CENTRE, 0}},
#else
         {MENUOPT_JUMP, "FET_DEF", TI_ENTER, SCR_DEFAULT_DISPLAY, 0, 320, 300, {MENU_ALIGN_CENTRE, 0}},
#endif
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_DISPLAY, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 46: Display's Interface page: PC's Display Setup's Brightness (first, by its slider: SLIDER_Y), Legend and
    // Subtitles, Menu Style (#5680), and PC's Language screen (Options' row before). HUD Mode and Radar Mode are the
    // HUD page's, and Subtitles leads to the Subtitles page (the user's choices, 2026-12-14)
    {"FED_IFC",
     SCR_DISPLAY,
     2,
     {
         {MENUOPT_SLIDER_BRIGHTNESS, "FED_BRI", TI_OPTION, SCR_DISPLAY_INTERFACE, 0, 57, 127, {MENU_ALIGN_LEFT, 0}},
         // HUD Mode, Radar Mode and Legend are the HUD page's, and Subtitles leads to its own page (the user's
         // choices, 2026-12-14)
         {MENUOPT_JUMP, "FED_STP", TI_ENTER, SCR_DISPLAY_SUBTITLES, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_MENU_STYLE, "FED_MNS", TI_OPTION, SCR_DISPLAY_INTERFACE, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_JUMP, "FEH_LAN", TI_ENTER, SCR_LANGUAGE, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_JUMP, "FET_DEF", TI_ENTER, SCR_DEFAULT_INTERFACE, 0, 320, 265, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_DISPLAY, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 47: Options' Other page (FED_BL4, PC's own "Other"): the rest of the settings PC hasn't
    {"FED_BL4",
     SCR_OPTIONS,
     4,
     {
         {MENUOPT_HUD_ASPECT, "FED_HAS", TI_OPTION, SCR_DISPLAY_OTHER, 0, 57, 127, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_HUD_SCALE, "FED_HSC", TI_OPTION, SCR_DISPLAY_OTHER, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_JUMP, "FED_STP", TI_ENTER, SCR_DISPLAY_SUBTITLES, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_FRAME_PACING, "FED_FPC", TI_OPTION, SCR_DISPLAY_OTHER, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_SKIP_INTRO, "FED_SKI", TI_OPTION, SCR_DISPLAY_OTHER, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_DISCORD, "FED_DRP", TI_OPTION, SCR_DISPLAY_OTHER, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
#if !defined(__APPLE__)
         {MENUOPT_STARTUP_WINDOW, "FED_SUW", TI_OPTION, SCR_DISPLAY_OTHER, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
#endif
         {MENUOPT_JUMP, "FET_DEF", TI_ENTER, SCR_DEFAULT_OTHER, 0, 320, 345, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_OPTIONS, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 48, 49, 50: the Graphics, Interface and Other pages' Restore Defaults, as the Screen page's (23)
    {"FED_GFX",
     SCR_DISPLAY_ADVANCED,
     10,
     {
         {MENU_SUBTITLE, "FED_RDP", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_JUMP, "FEM_NO", TI_ENTER, SCR_DISPLAY_ADVANCED, 0, 320, 215, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_DEFAULT, "FEM_YES", TI_ENTER, SCR_DISPLAY_ADVANCED, 0, 320, 240, {MENU_ALIGN_CENTRE, 0}},
     }},
    {"FED_IFC",
     SCR_DISPLAY_INTERFACE,
     4,
     {
         {MENU_SUBTITLE, "FED_RDP", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_JUMP, "FEM_NO", TI_ENTER, SCR_DISPLAY_INTERFACE, 0, 320, 215, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_DEFAULT, "FEM_YES", TI_ENTER, SCR_DISPLAY_INTERFACE, 0, 320, 240, {MENU_ALIGN_CENTRE, 0}},
     }},
    {"FED_BL4",
     SCR_DISPLAY_OTHER,
#if !defined(__APPLE__)
     7,
#else
     6,
#endif
     {
         {MENU_SUBTITLE, "FED_RDP", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_JUMP, "FEM_NO", TI_ENTER, SCR_DISPLAY_OTHER, 0, 320, 215, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_DEFAULT, "FEM_YES", TI_ENTER, SCR_DISPLAY_OTHER, 0, 320, 240, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 51: Display's HUD page (FED_HPG; the user's request and layout, 2026-12-14): PC's HUD Mode and Radar Mode
    // (Interface's before), and not PC's, HUD Aspect, 4:3 (the HUD in the 4:3 box in the middle, #5554) or Widescreen
    // (at the screen's edges), and HUD Scale, 50% to 150% (CSprite2d::SetHudAnchor; the menus' text too); and PC's
    // Legend, with Radar Mode. Its Display row is fourth, so Display's Back is 25 lower than #5683's 290
    {"FED_HPG",
     SCR_DISPLAY,
     3,
     {
         {MENUOPT_HUD_MODE, "FED_HUD", TI_OPTION, SCR_DISPLAY_HUD, 0, 57, 127, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_RADAR_MODE, "FED_RDR", TI_OPTION, SCR_DISPLAY_HUD, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_LEGEND, "MAP_LEG", TI_OPTION, SCR_DISPLAY_HUD, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_HUD_ASPECT, "FED_HAS", TI_OPTION, SCR_DISPLAY_HUD, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_HUD_SCALE, "FED_HSC", TI_OPTION, SCR_DISPLAY_HUD, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_JUMP, "FET_DEF", TI_ENTER, SCR_DEFAULT_HUD, 0, 320, 330, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_DISPLAY, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 52: the HUD page's Restore Defaults, as the other pages'
    {"FED_HPG",
     SCR_DISPLAY_HUD,
     5,
     {
         {MENU_SUBTITLE, "FED_RDP", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_JUMP, "FEM_NO", TI_ENTER, SCR_DISPLAY_HUD, 0, 320, 215, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_DEFAULT, "FEM_YES", TI_ENTER, SCR_DISPLAY_HUD, 0, 320, 240, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 53: Display > Interface's Subtitles page (FED_STP; the user's request, 2026-12-14): PC's Subtitles switch
    // (Interface's row before), and not PC's, the subtitles' Size (50% to 200%, independent of HUD Scale), Colour,
    // Background (off or a colour) and its Opacity (CHud::DrawSubtitles)
    {"FED_STP",
     SCR_DISPLAY_OTHER,
     2,
     {
         {MENUOPT_ONOFF_SUBTITLES, "FED_SUB", TI_OPTION, SCR_DISPLAY_SUBTITLES, 0, 57, 127, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SUBTITLE_SIZE, "FED_SSZ", TI_OPTION, SCR_DISPLAY_SUBTITLES, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SUBTITLE_COLOUR, "FED_SCL", TI_OPTION, SCR_DISPLAY_SUBTITLES, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SUBTITLE_BACKGROUND, "FED_SBG", TI_OPTION, SCR_DISPLAY_SUBTITLES, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_SUBTITLE_OPACITY, "FED_SOP", TI_OPTION, SCR_DISPLAY_SUBTITLES, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_JUMP, "FET_DEF", TI_ENTER, SCR_DEFAULT_SUBTITLES, 0, 320, 330, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_DISPLAY_OTHER, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 54: the Subtitles page's Restore Defaults
    {"FED_STP",
     SCR_DISPLAY_SUBTITLES,
     5,
     {
         {MENU_SUBTITLE, "FED_RDP", TI_STRING, 0, 0, 0, 0, {0, 0}},
         {MENUOPT_JUMP, "FEM_NO", TI_ENTER, SCR_DISPLAY_SUBTITLES, 0, 320, 215, {MENU_ALIGN_CENTRE, 0}},
         {MENUOPT_DEFAULT, "FEM_YES", TI_ENTER, SCR_DISPLAY_SUBTITLES, 0, 320, 240, {MENU_ALIGN_CENTRE, 0}},
     }},
    // 55: Advanced's (Graphics') PS2 Graphics page, not PC's (Ps2Picture.h). As many rows as a page holds, 27 apart; Like the
    // Original PS2 is its Restore Defaults
    {"PS2_PAG",
     SCR_DISPLAY_ADVANCED,
     9,
     {
         {MENUOPT_PS2_GRAPHICS, "PS2_TIT", TI_OPTION, SCR_DISPLAY_PS2, 0, 57, 95, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_PS2_ORIGINAL, "PS2_ORG", TI_OPTION, SCR_DISPLAY_PS2, 0, 57, 122, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_PS2_COLOUR_TONE, "PS2_TON", TI_OPTION, SCR_DISPLAY_PS2, 0, 57, 149, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_ONOFF_FRAME, "FED_FRR", TI_OPTION, SCR_DISPLAY_PS2, 0, 57, 176, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_PS2_RESOLUTION, "PS2_RES", TI_OPTION, SCR_DISPLAY_PS2, 0, 57, 203, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_PS2_SHAPE, "PS2_SHP", TI_OPTION, SCR_DISPLAY_PS2, 0, 57, 230, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_PS2_SOFTENING, "PS2_SFT", TI_OPTION, SCR_DISPLAY_PS2, 0, 57, 257, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_PS2_SCALING, "PS2_SCL", TI_OPTION, SCR_DISPLAY_PS2, 0, 57, 284, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_PS2_COLOURS16, "PS2_DTH", TI_OPTION, SCR_DISPLAY_PS2, 0, 57, 311, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_PS2_ALPHA_TEST, "PS2_ALP", TI_OPTION, SCR_DISPLAY_PS2, 0, 57, 338, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_PS2_SHARP_HUD, "PS2_SHH", TI_OPTION, SCR_DISPLAY_PS2, 0, 57, 365, {MENU_ALIGN_LEFT, 0}},
         {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_DISPLAY_ADVANCED, 0, 320, 397, {MENU_ALIGN_CENTRE, 0}},
     }},
};

// the table in use (#5680): PC's until the menu style is read (Frontend_PS2.cpp's UseMenuStyleTable)
sMenuScreen *aScreens = aScreensPC;

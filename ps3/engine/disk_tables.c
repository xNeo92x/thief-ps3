// Made by tools/ps3/disktables.py from the types of the engine. Do not edit.
//
// The fields of the structures in the data files that have to be converted on
// a big-endian machine, see h/diskorder.h.
#include <diskorder.h>

#define TABLE(number, symbol, name, size, count, fields) \
   extern const sDiskTable table##number __asm__(symbol); \
   const sDiskTable table##number = {size, count, fields, name}

static const sDiskField fields0[] = {
   {0, 5, kDisk32, 0}, {96, 4, kDisk32, 0},
};
TABLE(0, "_ZN12sDiskTableOfIN12_GLOBAL__N_114sMpsMotionDiskEE5tableE", "(anonymous namespace)::sMpsMotionDisk", 112, 2, fields0);
static const sDiskField fields1[] = {
   {4, 4, kDisk32, 0}, {24, 4, kDisk16, 0}, {32, 9, kDisk32, 0},
};
TABLE(1, "_ZN12sDiskTableOfI10_mms_modelE5tableE", "_mms_model", 68, 3, fields1);
static const sDiskField fields2[] = {
   {0, 4, kDisk16, 0}, {8, 1, kDisk32, 0}, {12, 2, kDisk16, 0},
};
TABLE(2, "_ZN12sDiskTableOfI9_mms_pgonE5tableE", "_mms_pgon", 16, 3, fields2);
static const sDiskField fields3[] = {
   {0, 1, kDisk32, 0}, {8, 6, kDisk16, 0},
};
TABLE(3, "_ZN12sDiskTableOfI12_mms_segmentE5tableE", "_mms_segment", 20, 2, fields3);
static const sDiskField fields4[] = {
   {16, 6, kDisk32, 0}, {44, 6, kDisk16, 0},
};
TABLE(4, "_ZN12sDiskTableOfI10_mms_smatrE5tableE", "_mms_smatr", 56, 2, fields4);
static const sDiskField fields5[] = {
   {0, 8, kDisk16, 0},
};
TABLE(5, "_ZN12sDiskTableOfI12_mms_smatsegE5tableE", "_mms_smatseg", 16, 1, fields5);
static const sDiskField fields6[] = {
   {16, 2, kDisk32, 0}, {28, 6, kDisk16, 0},
};
TABLE(6, "_ZN12sDiskTableOfI11_mms_ssmatrE5tableE", "_mms_ssmatr", 40, 2, fields6);
static const sDiskField fields7[] = {
   {0, 2, kDisk32, 0}, {8, 2, kDisk16, 0},
};
TABLE(7, "_ZN12sDiskTableOfI12AmbientSoundE5tableE", "AmbientSound", 60, 2, fields7);
static const sDiskField fields8[] = {
   {0, 2, kDisk32, 0},
};
TABLE(8, "_ZN12sDiskTableOfI11blockHeaderE5tableE", "blockHeader", 8, 1, fields8);
static const sDiskField fields9[] = {
   {12, 3, kDisk32, 0},
};
TABLE(9, "_ZN12sDiskTableOfI21BufTagFileBlockHeaderE5tableE", "BufTagFileBlockHeader", 24, 1, fields9);
static const sDiskField fields10[] = {
   {0, 3, kDisk32, 0},
};
TABLE(10, "_ZN12sDiskTableOfI16BufTagFileHeaderE5tableE", "BufTagFileHeader", 272, 1, fields10);
static const sDiskField fields11[] = {
   {12, 2, kDisk32, 0},
};
TABLE(11, "_ZN12sDiskTableOfI16BufTagTableEntryE5tableE", "BufTagTableEntry", 20, 1, fields11);
static const sDiskField fields12[] = {
   {0, 17, kDisk32, 0},
};
TABLE(12, "_ZN12sDiskTableOfI18cAIAlertSenseMultsE5tableE", "cAIAlertSenseMults", 68, 1, fields12);
static const sDiskField fields13[] = {
   {0, 4, kDisk32, 0},
};
TABLE(13, "_ZN12sDiskTableOfI17cAIAwareCapacitorE5tableE", "cAIAwareCapacitor", 16, 1, fields13);
static const sDiskField fields14[] = {
   {0, 3, kDisk32, 0},
};
TABLE(14, "_ZN12sDiskTableOfI15cAICameraParamsE5tableE", "cAICameraParams", 12, 1, fields14);
static const sDiskField fields15[] = {
   {0, 12, kDisk32, 0}, {304, 3, kDisk32, 0}, {572, 3, kDisk32, 0}, {840, 3, kDisk32, 0},
   {1108, 3, kDisk32, 0}, {1376, 3, kDisk32, 0}, {1644, 3, kDisk32, 0}, {1912, 3, kDisk32, 0},
   {2180, 3, kDisk32, 0}, {2448, 3, kDisk32, 0}, {2716, 3, kDisk32, 0}, {2984, 3, kDisk32, 0},
   {3252, 3, kDisk32, 0}, {3520, 3, kDisk32, 0}, {3788, 3, kDisk32, 0}, {4056, 3, kDisk32, 0},
   {4324, 3, kDisk32, 0}, {4592, 3, kDisk32, 0}, {4860, 3, kDisk32, 0}, {5128, 3, kDisk32, 0},
   {5396, 3, kDisk32, 0}, {5664, 3, kDisk32, 0}, {5932, 3, kDisk32, 0}, {6200, 3, kDisk32, 0},
   {6468, 3, kDisk32, 0}, {6736, 3, kDisk32, 0}, {7004, 3, kDisk32, 0}, {7272, 3, kDisk32, 0},
   {7540, 3, kDisk32, 0}, {7808, 3, kDisk32, 0}, {8076, 3, kDisk32, 0}, {8344, 3, kDisk32, 0},
   {8612, 3, kDisk32, 0}, {8880, 3, kDisk32, 0}, {9148, 3, kDisk32, 0}, {9416, 3, kDisk32, 0},
   {9684, 3, kDisk32, 0}, {9952, 3, kDisk32, 0}, {10220, 3, kDisk32, 0}, {10488, 3, kDisk32, 0},
   {10756, 3, kDisk32, 0}, {11024, 3, kDisk32, 0}, {11292, 3, kDisk32, 0}, {11560, 3, kDisk32, 0},
   {11828, 3, kDisk32, 0}, {12096, 3, kDisk32, 0}, {12364, 3, kDisk32, 0}, {12632, 3, kDisk32, 0},
   {12900, 3, kDisk32, 0}, {13168, 3, kDisk32, 0}, {13436, 3, kDisk32, 0}, {13704, 3, kDisk32, 0},
   {13972, 3, kDisk32, 0}, {14240, 3, kDisk32, 0}, {14508, 3, kDisk32, 0}, {14776, 3, kDisk32, 0},
   {15044, 3, kDisk32, 0}, {15312, 3, kDisk32, 0}, {15580, 3, kDisk32, 0}, {15848, 3, kDisk32, 0},
   {16116, 3, kDisk32, 0}, {16384, 3, kDisk32, 0}, {16652, 3, kDisk32, 0}, {16920, 3, kDisk32, 0},
   {17188, 3, kDisk32, 0}, {17456, 3, kDisk32, 0}, {17724, 3, kDisk32, 0}, {17992, 3, kDisk32, 0},
   {18260, 3, kDisk32, 0}, {18528, 3, kDisk32, 0}, {18796, 3, kDisk32, 0}, {19064, 3, kDisk32, 0},
};
TABLE(15, "_ZN12sDiskTableOfI19cAIConversationDescE5tableE", "cAIConversationDesc", 19332, 72, fields15);
static const sDiskField fields16[] = {
   {0, 7, kDisk32, 0},
};
TABLE(16, "_ZN12sDiskTableOfI15cAIDeviceParamsE5tableE", "cAIDeviceParams", 28, 1, fields16);
static const sDiskField fields17[] = {
   {0, 9, kDisk32, 0},
};
TABLE(17, "_ZN12sDiskTableOfI13cAIEfficiencyE5tableE", "cAIEfficiency", 36, 1, fields17);
static const sDiskField fields18[] = {
   {0, 3, kDisk32, 0},
};
TABLE(18, "_ZN12sDiskTableOfI19cAINonCombatDmgRespE5tableE", "cAINonCombatDmgResp", 12, 1, fields18);
static const sDiskField fields19[] = {
   {0, 9, kDisk32, 0},
};
TABLE(19, "_ZN12sDiskTableOfI24cAIRangedApplicabilitiesE5tableE", "cAIRangedApplicabilities", 36, 1, fields19);
static const sDiskField fields20[] = {
   {0, 7, kDisk32, 0},
};
TABLE(20, "_ZN12sDiskTableOfI19cAIRangedCombatPropE5tableE", "cAIRangedCombatProp", 28, 1, fields20);
static const sDiskField fields21[] = {
   {0, 6, kDisk32, 0},
};
TABLE(21, "_ZN12sDiskTableOfI19cAIRangedFleeParamsE5tableE", "cAIRangedFleeParams", 24, 1, fields21);
static const sDiskField fields22[] = {
   {0, 4, kDisk32, 0},
};
TABLE(22, "_ZN12sDiskTableOfI15cAIRangedRangesE5tableE", "cAIRangedRanges", 16, 1, fields22);
static const sDiskField fields23[] = {
   {0, 11, kDisk32, 0},
};
TABLE(23, "_ZN12sDiskTableOfI20cAIRangedShootParamsE5tableE", "cAIRangedShootParams", 44, 1, fields23);
static const sDiskField fields24[] = {
   {0, 3, kDisk32, 0},
};
TABLE(24, "_ZN12sDiskTableOfI14cAIRangedWoundE5tableE", "cAIRangedWound", 12, 1, fields24);
static const sDiskField fields25[] = {
   {0, 4, kDisk32, 0},
};
TABLE(25, "_ZN12sDiskTableOfI15cAITurretParamsE5tableE", "cAITurretParams", 16, 1, fields25);
static const sDiskField fields26[] = {
   {0, 12, kDisk32, 0},
};
TABLE(26, "_ZN12sDiskTableOfI20cAIVisibilityControlE5tableE", "cAIVisibilityControl", 48, 1, fields26);
static const sDiskField fields27[] = {
   {0, 6, kDisk32, 0},
};
TABLE(27, "_ZN12sDiskTableOfI17cAIVisibilityModsE5tableE", "cAIVisibilityMods", 24, 1, fields27);
static const sDiskField fields28[] = {
   {0, 59, kDisk32, 0},
};
TABLE(28, "_ZN12sDiskTableOfI13cAIVisionDescE5tableE", "cAIVisionDesc", 236, 1, fields28);
static const sDiskField fields29[] = {
   {0, 5, kDisk32, 0}, {20, 6, kDisk16, 0}, {32, 1, kDisk32, 0},
};
TABLE(29, "_ZN12sDiskTableOfI6CameraE5tableE", "Camera", 36, 3, fields29);
static const sDiskField fields30[] = {
   {0, 34, kDisk32, 0},
};
TABLE(30, "_ZN12sDiskTableOfI13cBaseGunDescsE5tableE", "cBaseGunDescs", 136, 1, fields30);
static const sDiskField fields31[] = {
   {0, 1, kDisk32, 0}, {4, 4, kDisk16, 0}, {12, 3, kDisk32, 0}, {24, 2, kDisk16, 0},
   {28, 2, kDisk32, 0}, {36, 4, kDisk16, 0}, {44, 3, kDisk32, 0}, {56, 2, kDisk16, 0},
   {60, 2, kDisk32, 0}, {68, 4, kDisk16, 0}, {76, 3, kDisk32, 0}, {88, 2, kDisk16, 0},
   {92, 1, kDisk32, 0},
};
TABLE(31, "_ZN12sDiskTableOfI9cGunKicksE5tableE", "cGunKicks", 96, 13, fields31);
static const sDiskField fields32[] = {
   {0, 1, kDisk32, 0},
};
TABLE(32, "_ZN12sDiskTableOfIN10cInventory4sSelEE5tableE", "cInventory::sSel", 4, 1, fields32);
static const sDiskField fields33[] = {
   {0, 2, kDisk32, 0},
};
TABLE(33, "_ZN12sDiskTableOfI18cMovingTerrainPropE5tableE", "cMovingTerrainProp", 8, 1, fields33);
static const sDiskField fields34[] = {
   {0, 3, kDisk32, 0},
};
TABLE(34, "_ZN12sDiskTableOfI10cMxsVectorE5tableE", "cMxsVector", 12, 1, fields34);
static const sDiskField fields35[] = {
   {0, 2, kDisk32, 0}, {72, 2, kDisk32, 0},
};
TABLE(35, "_ZN12sDiskTableOfIN11cNetManager7sNetTagEE5tableE", "cNetManager::sNetTag", 80, 2, fields35);
static const sDiskField fields36[] = {
   {0, 2, kDisk32, 0},
};
TABLE(36, "_ZN12sDiskTableOfI9ColorInfoE5tableE", "ColorInfo", 8, 1, fields36);
static const sDiskField fields37[] = {
   {0, 4, kDisk32, 0},
};
TABLE(37, "_ZN12sDiskTableOfIN19cPeriodicPropagator8sContactEE5tableE", "cPeriodicPropagator::sContact", 16, 1, fields37);
static const sDiskField fields38[] = {
   {0, 13, kDisk32, 0},
};
TABLE(38, "_ZN12sDiskTableOfI13cPhysAttrPropE5tableE", "cPhysAttrProp", 52, 1, fields38);
static const sDiskField fields39[] = {
   {0, 10, kDisk32, 0},
};
TABLE(39, "_ZN12sDiskTableOfI16cPhysControlPropE5tableE", "cPhysControlProp", 40, 1, fields39);
static const sDiskField fields40[] = {
   {0, 13, kDisk32, 0},
};
TABLE(40, "_ZN12sDiskTableOfI13cPhysDimsPropE5tableE", "cPhysDimsProp", 52, 1, fields40);
static const sDiskField fields41[] = {
   {0, 12, kDisk32, 0},
};
TABLE(41, "_ZN12sDiskTableOfI14cPhysStatePropE5tableE", "cPhysStateProp", 48, 1, fields41);
static const sDiskField fields42[] = {
   {0, 4, kDisk32, 0},
};
TABLE(42, "_ZN12sDiskTableOfI13cPhysTypePropE5tableE", "cPhysTypeProp", 16, 1, fields42);
TABLE(43, "_ZN12sDiskTableOfI7cPuppetE5tableE", "cPuppet", 0, 0, 0);
static const sDiskField fields44[] = {
   {0, 3, kDisk32, 0},
};
TABLE(44, "_ZN12sDiskTableOfI7cScrVecE5tableE", "cScrVec", 12, 1, fields44);
static const sDiskField fields45[] = {
   {0, 6, kDisk32, 0}, {40, 6, kDisk32, 0},
};
TABLE(45, "_ZN12sDiskTableOfI12cSoundRecordE5tableE", "cSoundRecord", 192, 2, fields45);
static const sDiskField fields46[] = {
   {4, 6, kDisk32, 0},
};
TABLE(46, "_ZN12sDiskTableOfI15FlashbombRenderE5tableE", "FlashbombRender", 28, 1, fields46);
static const sDiskField fields47[] = {
   {0, 1, kDisk32, 0},
};
TABLE(47, "_ZN12sDiskTableOfI20FrameAnimationConfigE5tableE", "FrameAnimationConfig", 8, 1, fields47);
static const sDiskField fields48[] = {
   {0, 1, kDisk16, 0}, {4, 1, kDisk16, 0}, {6, 1, kDisk32, 0}, {10, 1, kDisk16, 0}, {36, 2, kDisk16, 0},
   {72, 2, kDisk32, 0}, {80, 3, kDisk16, 0},
};
TABLE(48, "_ZN12sDiskTableOfI8grs_fontE5tableE", "grs_font", 86, 7, fields48);
TABLE(49, "_ZN12sDiskTableOfI5LabelE5tableE", "Label", 16, 0, 0);
static const sDiskField fields50[] = {
   {0, 3, kDisk32, 0}, {12, 17, kDisk16, 0}, {46, 64, kDisk32, 0},
};
TABLE(50, "_ZN12sDiskTableOfI9limb_diskE5tableE", "limb_disk", 302, 3, fields50);
static const sDiskField fields51[] = {
   {0, 2, kDisk16, 0}, {4, 1, kDisk32, 0},
};
TABLE(51, "_ZN12sDiskTableOfI9mds_lightE5tableE", "mds_light", 8, 2, fields51);
static const sDiskField fields52[] = {
   {20, 2, kDisk32, 0},
};
TABLE(52, "_ZN12sDiskTableOfI7mds_matE5tableE", "mds_mat", 28, 1, fields52);
static const sDiskField fields53[] = {
   {4, 1, kDisk32, 0}, {16, 11, kDisk32, 0}, {60, 3, kDisk16, 0}, {72, 15, kDisk32, 0},
   {132, 1, kDisk16, 0},
};
TABLE(53, "_ZN12sDiskTableOfI9mds_modelE5tableE", "mds_model", 136, 5, fields53);
static const sDiskField fields54[] = {
   {1, 4, kDisk32, 0}, {17, 4, kDisk16, 0},
};
TABLE(54, "_ZN12sDiskTableOfI13mds_node_callE5tableE", "mds_node_call", 23, 2, fields54);
static const sDiskField fields55[] = {
   {1, 4, kDisk32, 0}, {17, 2, kDisk16, 0},
};
TABLE(55, "_ZN12sDiskTableOfI12mds_node_rawE5tableE", "mds_node_raw", 19, 2, fields55);
static const sDiskField fields56[] = {
   {1, 4, kDisk32, 0}, {17, 2, kDisk16, 0}, {21, 1, kDisk32, 0}, {25, 4, kDisk16, 0},
};
TABLE(56, "_ZN12sDiskTableOfI14mds_node_splitE5tableE", "mds_node_split", 31, 4, fields56);
static const sDiskField fields57[] = {
   {1, 1, kDisk16, 0},
};
TABLE(57, "_ZN12sDiskTableOfI15mds_node_subobjE5tableE", "mds_node_subobj", 3, 1, fields57);
static const sDiskField fields58[] = {
   {1, 4, kDisk32, 0}, {17, 1, kDisk16, 0},
};
TABLE(58, "_ZN12sDiskTableOfI14mds_node_vcallE5tableE", "mds_node_vcall", 19, 2, fields58);
static const sDiskField fields59[] = {
   {0, 2, kDisk16, 0}, {6, 1, kDisk16, 0}, {8, 1, kDisk32, 0}, {12, 1, kDisk16, 0},
};
TABLE(59, "_ZN12sDiskTableOfI8mds_pgonE5tableE", "mds_pgon", 12, 4, fields59);
static const sDiskField fields60[] = {
   {12, 15, kDisk32, 0}, {72, 12, kDisk16, 0},
};
TABLE(60, "_ZN12sDiskTableOfI10mds_subobjE5tableE", "mds_subobj", 96, 2, fields60);
TABLE(61, "_ZN12sDiskTableOfI13MissionHeaderE5tableE", "MissionHeader", 512, 0, 0);
static const sDiskField fields62[] = {
   {0, 12, kDisk32, 0},
};
TABLE(62, "_ZN12sDiskTableOfI15mls_multi_lightE5tableE", "mls_multi_light", 48, 1, fields62);
static const sDiskField fields63[] = {
   {0, 3, kDisk32, 0},
};
TABLE(63, "_ZN12sDiskTableOfI15mps_comp_motionE5tableE", "mps_comp_motion", 12, 1, fields63);
static const sDiskField fields64[] = {
   {0, 2, kDisk32, 0},
};
TABLE(64, "_ZN12sDiskTableOfI15mps_motion_flagE5tableE", "mps_motion_flag", 8, 1, fields64);
static const sDiskField fields65[] = {
   {0, 3, kDisk16, 0},
};
TABLE(65, "_ZN12sDiskTableOfI10mxs_angvecE5tableE", "mxs_angvec", 6, 1, fields65);
static const sDiskField fields66[] = {
   {0, 9, kDisk32, 0},
};
TABLE(66, "_ZN12sDiskTableOfI10mxs_matrixE5tableE", "mxs_matrix", 36, 1, fields66);
static const sDiskField fields67[] = {
   {0, 3, kDisk32, 0},
};
TABLE(67, "_ZN12sDiskTableOfI10mxs_vectorE5tableE", "mxs_vector", 12, 1, fields67);
static const sDiskField fields68[] = {
   {0, 2, kDisk32, 0},
};
TABLE(68, "_ZN12sDiskTableOfI9ObjHeaderE5tableE", "ObjHeader", 8, 1, fields68);
static const sDiskField fields69[] = {
   {4, 6, kDisk16, 0}, {66, 2, kDisk16, 0},
};
TABLE(69, "_ZN12sDiskTableOfI7PCXHEADE5tableE", "PCXHEAD", 128, 2, fields69);
static const sDiskField fields70[] = {
   {0, 3, kDisk32, 0}, {12, 1, kDisk16, 0}, {16, 1, kDisk32, 0},
};
TABLE(70, "_ZN12sDiskTableOfI16PortalCellMotionE5tableE", "PortalCellMotion", 24, 3, fields70);
static const sDiskField fields71[] = {
   {0, 4, kDisk32, 0},
};
TABLE(71, "_ZN12sDiskTableOfI11PortalPlaneE5tableE", "PortalPlane", 16, 1, fields71);
static const sDiskField fields72[] = {
   {4, 1, kDisk16, 0},
};
TABLE(72, "_ZN12sDiskTableOfI17PortalPolygonCoreE5tableE", "PortalPolygonCore", 8, 1, fields72);
static const sDiskField fields73[] = {
   {0, 3, kDisk32, 0}, {12, 5, kDisk16, 0},
};
TABLE(73, "_ZN12sDiskTableOfI8PositionE5tableE", "Position", 24, 2, fields73);
static const sDiskField fields74[] = {
   {0, 4, kDisk16, 0},
};
TABLE(74, "_ZN12sDiskTableOfI4RectE5tableE", "Rect", 8, 1, fields74);
static const sDiskField fields75[] = {
   {0, 3, kDisk32, 0},
};
TABLE(75, "_ZN12sDiskTableOfI18sAcousticsPropertyE5tableE", "sAcousticsProperty", 12, 1, fields75);
TABLE(76, "_ZN12sDiskTableOfI16sAdvPickSoundCfgE5tableE", "sAdvPickSoundCfg", 648, 0, 0);
static const sDiskField fields77[] = {
   {0, 13, kDisk32, 0},
};
TABLE(77, "_ZN12sDiskTableOfI16sAdvPickStateCfgE5tableE", "sAdvPickStateCfg", 52, 1, fields77);
static const sDiskField fields78[] = {
   {0, 27, kDisk32, 0},
};
TABLE(78, "_ZN12sDiskTableOfI16sAdvPickTransCfgE5tableE", "sAdvPickTransCfg", 108, 1, fields78);
static const sDiskField fields79[] = {
   {0, 18, kDisk32, 0},
};
TABLE(79, "_ZN12sDiskTableOfI13sAIAcuitySetsE5tableE", "sAIAcuitySets", 72, 1, fields79);
static const sDiskField fields80[] = {
   {0, 3, kDisk32, 0},
};
TABLE(80, "_ZN12sDiskTableOfI11sAIAlertCapE5tableE", "sAIAlertCap", 12, 1, fields80);
static const sDiskField fields81[] = {
   {0, 2, kDisk32, 0},
};
TABLE(81, "_ZN12sDiskTableOfI12sAIAlertnessE5tableE", "sAIAlertness", 8, 1, fields81);
static const sDiskField fields82[] = {
   {0, 7, kDisk32, 0}, {284, 1, kDisk32, 0}, {544, 1, kDisk32, 0}, {804, 1, kDisk32, 0},
   {1064, 1, kDisk32, 0}, {1324, 1, kDisk32, 0}, {1584, 1, kDisk32, 0}, {1844, 1, kDisk32, 0},
   {2104, 1, kDisk32, 0}, {2364, 1, kDisk32, 0}, {2624, 1, kDisk32, 0}, {2884, 1, kDisk32, 0},
   {3144, 1, kDisk32, 0}, {3404, 1, kDisk32, 0}, {3664, 1, kDisk32, 0}, {3924, 1, kDisk32, 0},
};
TABLE(82, "_ZN12sDiskTableOfI16sAIAlertResponseE5tableE", "sAIAlertResponse", 4184, 16, fields82);
static const sDiskField fields83[] = {
   {0, 5, kDisk32, 0},
};
TABLE(83, "_ZN12sDiskTableOfI13sAIAwareDelayE5tableE", "sAIAwareDelay", 20, 1, fields83);
static const sDiskField fields84[] = {
   {0, 17, kDisk32, 0},
};
TABLE(84, "_ZN12sDiskTableOfI12sAIAwarenessE5tableE", "sAIAwareness", 68, 1, fields84);
static const sDiskField fields85[] = {
   {0, 6, kDisk32, 0}, {280, 1, kDisk32, 0}, {540, 1, kDisk32, 0}, {800, 1, kDisk32, 0},
   {1060, 1, kDisk32, 0}, {1320, 1, kDisk32, 0}, {1580, 1, kDisk32, 0}, {1840, 1, kDisk32, 0},
   {2100, 1, kDisk32, 0}, {2360, 1, kDisk32, 0}, {2620, 1, kDisk32, 0}, {2880, 1, kDisk32, 0},
   {3140, 1, kDisk32, 0}, {3400, 1, kDisk32, 0}, {3660, 1, kDisk32, 0}, {3920, 1, kDisk32, 0},
};
TABLE(85, "_ZN12sDiskTableOfI15sAIBodyResponseE5tableE", "sAIBodyResponse", 4180, 16, fields85);
static const sDiskField fields86[] = {
   {0, 3, kDisk32, 0}, {92, 2, kDisk32, 0}, {180, 2, kDisk32, 0}, {268, 2, kDisk32, 0},
   {356, 2, kDisk32, 0}, {444, 2, kDisk32, 0}, {532, 2, kDisk32, 0}, {620, 2, kDisk32, 0},
};
TABLE(86, "_ZN12sDiskTableOfI20sAIBroadcastSettingsE5tableE", "sAIBroadcastSettings", 708, 8, fields86);
TABLE(87, "_ZN12sDiskTableOfI17sAICameraLinkDataE5tableE", "sAICameraLinkData", 128, 0, 0);
static const sDiskField fields88[] = {
   {0, 2, kDisk32, 0},
};
TABLE(88, "_ZN12sDiskTableOfI11sAICellDoorE5tableE", "sAICellDoor", 8, 1, fields88);
static const sDiskField fields89[] = {
   {0, 4, kDisk32, 0},
};
TABLE(89, "_ZN12sDiskTableOfI15sAICombatTimingE5tableE", "sAICombatTiming", 16, 1, fields89);
static const sDiskField fields90[] = {
   {0, 16, kDisk32, 0},
};
TABLE(90, "_ZN12sDiskTableOfI16sAICreatureSizesE5tableE", "sAICreatureSizes", 64, 1, fields90);
static const sDiskField fields91[] = {
   {0, 15, kDisk32, 0}, {124, 28, kDisk32, 0},
};
TABLE(91, "_ZN12sDiskTableOfI14sAIDefendPointE5tableE", "sAIDefendPoint", 236, 2, fields91);
static const sDiskField fields92[] = {
   {0, 3, kDisk32, 0},
};
TABLE(92, "_ZN12sDiskTableOfI17sAIFleeConditionsE5tableE", "sAIFleeConditions", 12, 1, fields92);
static const sDiskField fields93[] = {
   {0, 3, kDisk32, 0},
};
TABLE(93, "_ZN12sDiskTableOfI11sAIFleeDestE5tableE", "sAIFleeDest", 12, 1, fields93);
static const sDiskField fields94[] = {
   {0, 10, kDisk32, 0},
};
TABLE(94, "_ZN12sDiskTableOfI13sAIFollowLinkE5tableE", "sAIFollowLink", 40, 1, fields94);
static const sDiskField fields95[] = {
   {0, 2, kDisk32, 0},
};
TABLE(95, "_ZN12sDiskTableOfI9sAIFrozenE5tableE", "sAIFrozen", 8, 1, fields95);
static const sDiskField fields96[] = {
   {0, 2, kDisk32, 0},
};
TABLE(96, "_ZN12sDiskTableOfI13sAIFrustratedE5tableE", "sAIFrustrated", 16, 1, fields96);
static const sDiskField fields97[] = {
   {0, 1, kDisk32, 0},
};
TABLE(97, "_ZN12sDiskTableOfI21sAIGamesysPathOptionsE5tableE", "sAIGamesysPathOptions", 4, 1, fields97);
static const sDiskField fields98[] = {
   {0, 7, kDisk32, 0}, {28, 1, kDisk16, 0},
};
TABLE(98, "_ZN12sDiskTableOfI10sAIGunDescE5tableE", "sAIGunDesc", 30, 2, fields98);
static const sDiskField fields99[] = {
   {0, 10, kDisk32, 0},
};
TABLE(99, "_ZN12sDiskTableOfI11sAIIdleDirsE5tableE", "sAIIdleDirs", 40, 1, fields99);
static const sDiskField fields100[] = {
   {0, 4, kDisk32, 0},
};
TABLE(100, "_ZN12sDiskTableOfI13sAIIdleOriginE5tableE", "sAIIdleOrigin", 16, 1, fields100);
static const sDiskField fields101[] = {
   {0, 14, kDisk32, 0},
};
TABLE(101, "_ZN12sDiskTableOfI9sAIInformE5tableE", "sAIInform", 56, 1, fields101);
static const sDiskField fields102[] = {
   {0, 8, kDisk32, 0}, {288, 1, kDisk32, 0}, {548, 1, kDisk32, 0}, {808, 1, kDisk32, 0},
   {1068, 1, kDisk32, 0}, {1328, 1, kDisk32, 0}, {1588, 1, kDisk32, 0}, {1848, 1, kDisk32, 0},
};
TABLE(102, "_ZN12sDiskTableOfI17sAIInformResponseE5tableE", "sAIInformResponse", 2108, 8, fields102);
static const sDiskField fields103[] = {
   {0, 1, kDisk16, 0},
};
TABLE(103, "_ZN12sDiskTableOfI11sAILinkDataE5tableE", "sAILinkData", 4, 1, fields103);
static const sDiskField fields104[] = {
   {0, 2, kDisk32, 0},
};
TABLE(104, "_ZN12sDiskTableOfI17sAIModeSuggestionE5tableE", "sAIModeSuggestion", 8, 1, fields104);
static const sDiskField fields105[] = {
   {0, 1, kDisk32, 0},
};
TABLE(105, "_ZN12sDiskTableOfI13sAINoFleeLinkE5tableE", "sAINoFleeLink", 4, 1, fields105);
static const sDiskField fields106[] = {
   {0, 2, kDisk32, 0},
};
TABLE(106, "_ZN12sDiskTableOfI14sAIObjectAvoidE5tableE", "sAIObjectAvoid", 8, 1, fields106);
static const sDiskField fields107[] = {
   {0, 1, kDisk32, 0},
};
TABLE(107, "_ZN12sDiskTableOfI22sAIPathCell2VertexLinkE5tableE", "sAIPathCell2VertexLink", 4, 1, fields107);
static const sDiskField fields108[] = {
   {0, 6, kDisk16, 0}, {16, 3, kDisk32, 0},
};
TABLE(108, "_ZN12sDiskTableOfI17sAIPathCellDisk33E5tableE", "sAIPathCellDisk33", 32, 2, fields108);
static const sDiskField fields109[] = {
   {0, 6, kDisk32, 0}, {24, 1, kDisk16, 0}, {28, 3, kDisk32, 0},
};
TABLE(109, "_ZN12sDiskTableOfI17sAIPathCellDisk34E5tableE", "sAIPathCellDisk34", 44, 3, fields109);
static const sDiskField fields110[] = {
   {0, 3, kDisk16, 0},
};
TABLE(110, "_ZN12sDiskTableOfI21sAIPathCellLinkDisk33E5tableE", "sAIPathCellLinkDisk33", 8, 1, fields110);
static const sDiskField fields111[] = {
   {0, 3, kDisk32, 0}, {12, 2, kDisk16, 0},
};
TABLE(111, "_ZN12sDiskTableOfI21sAIPathCellLinkDisk34E5tableE", "sAIPathCellLinkDisk34", 16, 2, fields111);
static const sDiskField fields112[] = {
   {0, 4, kDisk32, 0},
};
TABLE(112, "_ZN12sDiskTableOfI21sAIPathCellObjMapDiskE5tableE", "sAIPathCellObjMapDisk", 16, 1, fields112);
static const sDiskField fields113[] = {
   {0, 4, kDisk32, 0},
};
TABLE(113, "_ZN12sDiskTableOfI16sAIPathCellPlaneE5tableE", "sAIPathCellPlane", 16, 1, fields113);
static const sDiskField fields114[] = {
   {0, 1, kDisk32, 0},
};
TABLE(114, "_ZN12sDiskTableOfI14sAIPathOptionsE5tableE", "sAIPathOptions", 4, 1, fields114);
static const sDiskField fields115[] = {
   {0, 4, kDisk32, 0},
};
TABLE(115, "_ZN12sDiskTableOfI13sAIPathVertexE5tableE", "sAIPathVertex", 16, 1, fields115);
static const sDiskField fields116[] = {
   {0, 13, kDisk32, 0},
};
TABLE(116, "_ZN12sDiskTableOfI16sAIProjectileRelE5tableE", "sAIProjectileRel", 52, 1, fields116);
TABLE(117, "_ZN12sDiskTableOfI7sAIPropE5tableE", "sAIProp", 32, 0, 0);
static const sDiskField fields118[] = {
   {0, 1, kDisk32, 0},
};
TABLE(118, "_ZN12sDiskTableOfI12sAIPsdScrActE5tableE", "sAIPsdScrAct", 260, 1, fields118);
static const sDiskField fields119[] = {
   {0, 12, kDisk32, 0}, {56, 2, kDisk32, 0}, {80, 2, kDisk32, 0}, {88, 1, kDisk16, 0},
   {92, 5, kDisk32, 0}, {144, 7, kDisk32, 0}, {176, 1, kDisk32, 0}, {212, 1, kDisk32, 0},
};
TABLE(119, "_ZN12sDiskTableOfI14sAIQueuedSoundE5tableE", "sAIQueuedSound", 216, 8, fields119);
static const sDiskField fields120[] = {
   {0, 6, kDisk32, 0}, {280, 1, kDisk32, 0}, {540, 1, kDisk32, 0}, {800, 1, kDisk32, 0},
   {1060, 1, kDisk32, 0}, {1320, 1, kDisk32, 0}, {1580, 1, kDisk32, 0}, {1840, 1, kDisk32, 0},
   {2100, 1, kDisk32, 0}, {2360, 1, kDisk32, 0}, {2620, 1, kDisk32, 0}, {2880, 1, kDisk32, 0},
   {3140, 1, kDisk32, 0}, {3400, 1, kDisk32, 0}, {3660, 1, kDisk32, 0}, {3920, 1, kDisk32, 0},
};
TABLE(120, "_ZN12sDiskTableOfI22sAISenseCombatResponseE5tableE", "sAISenseCombatResponse", 4180, 16, fields120);
static const sDiskField fields121[] = {
   {32, 6, kDisk32, 0}, {312, 1, kDisk32, 0}, {572, 1, kDisk32, 0}, {832, 1, kDisk32, 0},
   {1092, 1, kDisk32, 0}, {1352, 1, kDisk32, 0}, {1612, 1, kDisk32, 0}, {1872, 1, kDisk32, 0},
   {2132, 1, kDisk32, 0}, {2392, 1, kDisk32, 0}, {2652, 1, kDisk32, 0}, {2912, 1, kDisk32, 0},
   {3172, 1, kDisk32, 0}, {3432, 1, kDisk32, 0}, {3692, 1, kDisk32, 0}, {3952, 1, kDisk32, 0},
};
TABLE(121, "_ZN12sDiskTableOfI17sAISignalResponseE5tableE", "sAISignalResponse", 4212, 16, fields121);
static const sDiskField fields122[] = {
   {0, 6, kDisk32, 0},
};
TABLE(122, "_ZN12sDiskTableOfI14sAISoundTweaksE5tableE", "sAISoundTweaks", 24, 1, fields122);
static const sDiskField fields123[] = {
   {0, 1, kDisk32, 0}, {36, 1, kDisk32, 0},
};
TABLE(123, "_ZN12sDiskTableOfI12sAISoundTypeE5tableE", "sAISoundType", 40, 2, fields123);
static const sDiskField fields124[] = {
   {0, 1, kDisk32, 0},
};
TABLE(124, "_ZN12sDiskTableOfI17sAISuspiciousLinkE5tableE", "sAISuspiciousLink", 4, 1, fields124);
static const sDiskField fields125[] = {
   {0, 6, kDisk32, 0}, {280, 1, kDisk32, 0}, {540, 1, kDisk32, 0}, {800, 1, kDisk32, 0},
   {1060, 1, kDisk32, 0}, {1320, 1, kDisk32, 0}, {1580, 1, kDisk32, 0}, {1840, 1, kDisk32, 0},
   {2100, 1, kDisk32, 0}, {2360, 1, kDisk32, 0}, {2620, 1, kDisk32, 0}, {2880, 1, kDisk32, 0},
   {3140, 1, kDisk32, 0}, {3400, 1, kDisk32, 0}, {3660, 1, kDisk32, 0}, {3920, 1, kDisk32, 0},
};
TABLE(125, "_ZN12sDiskTableOfI21sAISuspiciousResponseE5tableE", "sAISuspiciousResponse", 4180, 16, fields125);
static const sDiskField fields126[] = {
   {0, 7, kDisk32, 0}, {284, 1, kDisk32, 0}, {544, 1, kDisk32, 0}, {804, 1, kDisk32, 0},
   {1064, 1, kDisk32, 0}, {1324, 1, kDisk32, 0}, {1584, 1, kDisk32, 0}, {1844, 1, kDisk32, 0},
   {2104, 1, kDisk32, 0}, {2364, 1, kDisk32, 0}, {2624, 1, kDisk32, 0}, {2884, 1, kDisk32, 0},
   {3144, 1, kDisk32, 0}, {3404, 1, kDisk32, 0}, {3664, 1, kDisk32, 0}, {3924, 1, kDisk32, 0},
};
TABLE(126, "_ZN12sDiskTableOfI17sAIThreatResponseE5tableE", "sAIThreatResponse", 4184, 16, fields126);
static const sDiskField fields127[] = {
   {0, 5, kDisk32, 0},
};
TABLE(127, "_ZN12sDiskTableOfI13sAIVisibilityE5tableE", "sAIVisibility", 20, 1, fields127);
static const sDiskField fields128[] = {
   {0, 30, kDisk32, 0}, {376, 1, kDisk32, 0}, {636, 1, kDisk32, 0}, {896, 1, kDisk32, 0},
   {1156, 1, kDisk32, 0}, {1416, 1, kDisk32, 0}, {1676, 1, kDisk32, 0}, {1936, 1, kDisk32, 0},
   {2196, 1, kDisk32, 0}, {2456, 1, kDisk32, 0}, {2716, 1, kDisk32, 0}, {2976, 1, kDisk32, 0},
   {3236, 1, kDisk32, 0}, {3496, 1, kDisk32, 0}, {3756, 1, kDisk32, 0}, {4016, 1, kDisk32, 0},
};
TABLE(128, "_ZN12sDiskTableOfI13sAIWatchPointE5tableE", "sAIWatchPoint", 4276, 16, fields128);
static const sDiskField fields129[] = {
   {0, 7, kDisk32, 0},
};
TABLE(129, "_ZN12sDiskTableOfI8sAltLinkE5tableE", "sAltLink", 28, 1, fields129);
static const sDiskField fields130[] = {
   {0, 3, kDisk32, 0},
};
TABLE(130, "_ZN12sDiskTableOfI15sAmapAnnotationE5tableE", "sAmapAnnotation", 140, 1, fields130);
static const sDiskField fields131[] = {
   {64, 1, kDisk32, 0},
};
TABLE(131, "_ZN12sDiskTableOfI16sAmbientPropertyE5tableE", "sAmbientProperty", 68, 1, fields131);
static const sDiskField fields132[] = {
   {0, 2, kDisk32, 0},
};
TABLE(132, "_ZN12sDiskTableOfI13sAmplifyParamE5tableE", "sAmplifyParam", 8, 1, fields132);
static const sDiskField fields133[] = {
   {0, 2, kDisk32, 0},
};
TABLE(133, "_ZN12sDiskTableOfI15sAngleLimitPropE5tableE", "sAngleLimitProp", 8, 1, fields133);
static const sDiskField fields134[] = {
   {0, 5, kDisk32, 0}, {20, 4, kDisk16, 0}, {28, 12, kDisk32, 0},
};
TABLE(134, "_ZN12sDiskTableOfI14sAnimLightPropE5tableE", "sAnimLightProp", 76, 3, fields134);
static const sDiskField fields135[] = {
   {0, 1, kDisk16, 0},
};
TABLE(135, "_ZN12sDiskTableOfI16sAnimLightToCellE5tableE", "sAnimLightToCell", 4, 1, fields135);
static const sDiskField fields136[] = {
   {0, 2, kDisk32, 0},
};
TABLE(136, "_ZN12sDiskTableOfI15sAnimTexOpsPropE5tableE", "sAnimTexOpsProp", 8, 1, fields136);
static const sDiskField fields137[] = {
   {0, 2, kDisk32, 0},
};
TABLE(137, "_ZN12sDiskTableOfI16sAutoMapPropertyE5tableE", "sAutoMapProperty", 8, 1, fields137);
static const sDiskField fields138[] = {
   {0, 1, kDisk32, 0},
};
TABLE(138, "_ZN12sDiskTableOfI6sAwareE5tableE", "sAware", 32, 1, fields138);
static const sDiskField fields139[] = {
   {0, 2, kDisk32, 0},
};
TABLE(139, "_ZN12sDiskTableOfI15sBashParamsPropE5tableE", "sBashParamsProp", 8, 1, fields139);
static const sDiskField fields140[] = {
   {0, 2, kDisk32, 0},
};
TABLE(140, "_ZN12sDiskTableOfI9sBashVarsE5tableE", "sBashVars", 8, 1, fields140);
static const sDiskField fields141[] = {
   {0, 7, kDisk32, 0},
};
TABLE(141, "_ZN12sDiskTableOfI9sBeltLinkE5tableE", "sBeltLink", 28, 1, fields141);
static const sDiskField fields142[] = {
   {0, 4, kDisk32, 0},
};
TABLE(142, "_ZN12sDiskTableOfI17sBitmapWorldspaceE5tableE", "sBitmapWorldspace", 16, 1, fields142);
static const sDiskField fields143[] = {
   {0, 4, kDisk32, 0},
};
TABLE(143, "_ZN12sDiskTableOfI13sBreathConfigE5tableE", "sBreathConfig", 16, 1, fields143);
static const sDiskField fields144[] = {
   {0, 3, kDisk32, 0},
};
TABLE(144, "_ZN12sDiskTableOfI10sCannisterE5tableE", "sCannister", 12, 1, fields144);
static const sDiskField fields145[] = {
   {0, 2, kDisk32, 0},
};
TABLE(145, "_ZN12sDiskTableOfI10sCellPlaneE5tableE", "sCellPlane", 8, 1, fields145);
static const sDiskField fields146[] = {
   {0, 1, kDisk32, 0},
};
TABLE(146, "_ZN12sDiskTableOfI10sCollParamE5tableE", "sCollParam", 4, 1, fields146);
static const sDiskField fields147[] = {
   {0, 1, kDisk32, 0}, {4, 3, kDisk16, 0}, {12, 11, kDisk32, 0},
};
TABLE(147, "_ZN12sDiskTableOfI11sCombatDataE5tableE", "sCombatData", 56, 3, fields147);
static const sDiskField fields148[] = {
   {0, 2, kDisk32, 0},
};
TABLE(148, "_ZN12sDiskTableOfI11sCombatVarsE5tableE", "sCombatVars", 8, 1, fields148);
static const sDiskField fields149[] = {
   {0, 8, kDisk32, 0}, {48, 1, kDisk32, 0},
};
TABLE(149, "_ZN12sDiskTableOfI12sCoronaLightE5tableE", "sCoronaLight", 52, 2, fields149);
static const sDiskField fields150[] = {
   {0, 3, kDisk32, 0},
};
TABLE(150, "_ZN12sDiskTableOfI12sCoverPtPropE5tableE", "sCoverPtProp", 12, 1, fields150);
static const sDiskField fields151[] = {
   {0, 15, kDisk32, 0},
};
TABLE(151, "_ZN12sDiskTableOfI19sCreatureAttachInfoE5tableE", "sCreatureAttachInfo", 60, 1, fields151);
static const sDiskField fields152[] = {
   {0, 1, kDisk32, 0}, {84, 3, kDisk32, 0},
};
TABLE(152, "_ZN12sDiskTableOfI13sCreaturePoseE5tableE", "sCreaturePose", 96, 2, fields152);
static const sDiskField fields153[] = {
   {0, 4, kDisk32, 0},
};
TABLE(153, "_ZN12sDiskTableOfI12sDamageParamE5tableE", "sDamageParam", 16, 1, fields153);
static const sDiskField fields154[] = {
   {0, 5, kDisk32, 0},
};
TABLE(154, "_ZN12sDiskTableOfI17sDeferredVelocityE5tableE", "sDeferredVelocity", 20, 1, fields154);
static const sDiskField fields155[] = {
   {0, 1, kDisk32, 0}, {4, 4, kDisk16, 0}, {12, 2, kDisk32, 0}, {20, 1, kDisk16, 0},
};
TABLE(155, "_ZN12sDiskTableOfI13sDirEndRecordE5tableE", "sDirEndRecord", 22, 4, fields155);
static const sDiskField fields156[] = {
   {0, 1, kDisk32, 0}, {4, 6, kDisk16, 0}, {16, 3, kDisk32, 0}, {28, 5, kDisk16, 0},
   {38, 2, kDisk32, 0},
};
TABLE(156, "_ZN12sDiskTableOfI14sDirFileRecordE5tableE", "sDirFileRecord", 46, 5, fields156);
static const sDiskField fields157[] = {
   {0, 3, kDisk32, 0}, {12, 2, kDisk16, 0}, {16, 6, kDisk32, 0},
};
TABLE(157, "_ZN12sDiskTableOfI9sDynamicsE5tableE", "sDynamics", 40, 3, fields157);
TABLE(158, "_ZN12sDiskTableOfI22sEnvSoundReactionParamE5tableE", "sEnvSoundReactionParam", 64, 0, 0);
static const sDiskField fields159[] = {
   {0, 2, kDisk32, 0},
};
TABLE(159, "_ZN12sDiskTableOfI15sExtraLightPropE5tableE", "sExtraLightProp", 8, 1, fields159);
static const sDiskField fields160[] = {
   {96, 1, kDisk32, 0}, {344, 1, kDisk32, 0},
};
TABLE(160, "_ZN12sDiskTableOfI10sFaceNamesE5tableE", "sFaceNames", 352, 2, fields160);
static const sDiskField fields161[] = {
   {0, 2, kDisk32, 0}, {16, 4, kDisk32, 0},
};
TABLE(161, "_ZN12sDiskTableOfI10sFaceStateE5tableE", "sFaceState", 32, 2, fields161);
static const sDiskField fields162[] = {
   {0, 2, kDisk32, 0},
};
TABLE(162, "_ZN12sDiskTableOfI10sFlashDataE5tableE", "sFlashData", 8, 1, fields162);
static const sDiskField fields163[] = {
   {0, 2, kDisk32, 0},
};
TABLE(163, "_ZN12sDiskTableOfI15sFleeRegionDataE5tableE", "sFleeRegionData", 8, 1, fields163);
static const sDiskField fields164[] = {
   {0, 6, kDisk32, 0},
};
TABLE(164, "_ZN12sDiskTableOfI8sFlinderE5tableE", "sFlinder", 24, 1, fields164);
static const sDiskField fields165[] = {
   {0, 4, kDisk32, 0},
};
TABLE(165, "_ZN12sDiskTableOfI15sFrameStatePropE5tableE", "sFrameStateProp", 16, 1, fields165);
static const sDiskField fields166[] = {
   {0, 1, kDisk32, 0},
};
TABLE(166, "_ZN12sDiskTableOfI20sFreezeReactionParamE5tableE", "sFreezeReactionParam", 4, 1, fields166);
static const sDiskField fields167[] = {
   {0, 4, kDisk32, 0},
};
TABLE(167, "_ZN12sDiskTableOfI9sFrobInfoE5tableE", "sFrobInfo", 16, 1, fields167);
static const sDiskField fields168[] = {
   {0, 8, kDisk32, 0}, {32, 3, kDisk16, 0}, {40, 1, kDisk32, 0},
};
TABLE(168, "_ZN12sDiskTableOfI17sGroundActionDataE5tableE", "sGroundActionData", 44, 3, fields168);
static const sDiskField fields169[] = {
   {0, 3, kDisk32, 0}, {12, 6, kDisk16, 0}, {24, 14, kDisk32, 0}, {88, 16, kDisk32, 0},
   {160, 1, kDisk32, 0}, {176, 2, kDisk16, 0}, {192, 2, kDisk32, 0},
};
TABLE(169, "_ZN12sDiskTableOfI15sGroundLocoDataE5tableE", "sGroundLocoData", 200, 7, fields169);
static const sDiskField fields170[] = {
   {0, 5, kDisk32, 0},
};
TABLE(170, "_ZN12sDiskTableOfI15sGunReliabilityE5tableE", "sGunReliability", 20, 1, fields170);
static const sDiskField fields171[] = {
   {0, 5, kDisk32, 0},
};
TABLE(171, "_ZN12sDiskTableOfI9sGunStateE5tableE", "sGunState", 20, 1, fields171);
static const sDiskField fields172[] = {
   {0, 1, kDisk32, 0},
};
TABLE(172, "_ZN12sDiskTableOfI14sHaloBlockDataE5tableE", "sHaloBlockData", 4, 1, fields172);
static const sDiskField fields173[] = {
   {0, 12, kDisk32, 0},
};
TABLE(173, "_ZN12sDiskTableOfI13sHearingStatsE5tableE", "sHearingStats", 48, 1, fields173);
static const sDiskField fields174[] = {
   {0, 13, kDisk32, 0},
};
TABLE(174, "_ZN12sDiskTableOfI16sHeatDiskClusterE5tableE", "sHeatDiskCluster", 52, 1, fields174);
static const sDiskField fields175[] = {
   {0, 1, kDisk32, 0},
};
TABLE(175, "_ZN12sDiskTableOfI14sInvRenderTypeE5tableE", "sInvRenderType", 20, 1, fields175);
static const sDiskField fields176[] = {
   {0, 6, kDisk32, 0},
};
TABLE(176, "_ZN12sDiskTableOfI9sJointPosE5tableE", "sJointPos", 24, 1, fields176);
static const sDiskField fields177[] = {
   {1, 1, kDisk32, 0},
};
TABLE(177, "_ZN12sDiskTableOfI8sKeyInfoE5tableE", "sKeyInfo", 6, 1, fields177);
static const sDiskField fields178[] = {
   {16, 1, kDisk32, 0},
};
TABLE(178, "_ZN12sDiskTableOfI19sLegacyRenderParamsE5tableE", "sLegacyRenderParams", 20, 1, fields178);
static const sDiskField fields179[] = {
   {0, 7, kDisk32, 0},
};
TABLE(179, "_ZN12sDiskTableOfI10sLightPropE5tableE", "sLightProp", 28, 1, fields179);
static const sDiskField fields180[] = {
   {0, 2, kDisk32, 0}, {8, 1, kDisk16, 0},
};
TABLE(180, "_ZN12sDiskTableOfI5sLinkE5tableE", "sLink", 10, 2, fields180);
static const sDiskField fields181[] = {
   {0, 1, kDisk32, 0}, {4, 5, kDisk16, 0}, {14, 3, kDisk32, 0}, {26, 2, kDisk16, 0},
};
TABLE(181, "_ZN12sDiskTableOfI16sLocalFileHeaderE5tableE", "sLocalFileHeader", 30, 4, fields181);
static const sDiskField fields182[] = {
   {0, 4, kDisk32, 0},
};
TABLE(182, "_ZN12sDiskTableOfI9sLootPropE5tableE", "sLootProp", 16, 1, fields182);
static const sDiskField fields183[] = {
   {0, 2, kDisk32, 0},
};
TABLE(183, "_ZN12sDiskTableOfI14sMapSourceDataE5tableE", "sMapSourceData", 8, 1, fields183);
static const sDiskField fields184[] = {
   {0, 4, kDisk32, 0},
};
TABLE(184, "_ZN12sDiskTableOfI13sMcMotorStateE5tableE", "sMcMotorState", 16, 1, fields184);
static const sDiskField fields185[] = {
   {0, 3, kDisk32, 0}, {12, 1, kDisk16, 0},
};
TABLE(185, "_ZN12sDiskTableOfI16sMedMoCellMotionE5tableE", "sMedMoCellMotion", 16, 2, fields185);
static const sDiskField fields186[] = {
   {0, 4, kDisk32, 0}, {16, 4, kDisk16, 0}, {24, 5, kDisk32, 0}, {44, 4, kDisk16, 0},
   {52, 5, kDisk32, 0}, {72, 4, kDisk16, 0}, {80, 5, kDisk32, 0}, {100, 4, kDisk16, 0},
   {108, 3, kDisk32, 0},
};
TABLE(186, "_ZN12sDiskTableOfI15sMeshAttachDiskE5tableE", "sMeshAttachDisk", 120, 9, fields186);
static const sDiskField fields187[] = {
   {392, 2, kDisk32, 0},
};
TABLE(187, "_ZN12sDiskTableOfI13sMeshTexRemapE5tableE", "sMeshTexRemap", 400, 1, fields187);
static const sDiskField fields188[] = {
   {0, 18, kDisk32, 0},
};
TABLE(188, "_ZN12sDiskTableOfI15sMGaitSkillDataE5tableE", "sMGaitSkillData", 72, 1, fields188);
static const sDiskField fields189[] = {
   {0, 3, kDisk32, 0}, {268, 9, kDisk32, 0},
};
TABLE(189, "_ZN12sDiskTableOfI20sMissionCelestialObjE5tableE", "sMissionCelestialObj", 304, 2, fields189);
static const sDiskField fields190[] = {
   {0, 3, kDisk32, 0}, {268, 32, kDisk32, 0},
};
TABLE(190, "_ZN12sDiskTableOfI16sMissionCloudObjE5tableE", "sMissionCloudObj", 396, 2, fields190);
static const sDiskField fields191[] = {
   {0, 1, kDisk32, 0},
};
TABLE(191, "_ZN12sDiskTableOfI12sMissionDataE5tableE", "sMissionData", 13, 1, fields191);
static const sDiskField fields192[] = {
   {0, 2, kDisk32, 0}, {520, 9, kDisk32, 0},
};
TABLE(192, "_ZN12sDiskTableOfI18sMissionDistantObjE5tableE", "sMissionDistantObj", 556, 2, fields192);
static const sDiskField fields193[] = {
   {0, 10, kDisk32, 0},
};
TABLE(193, "_ZN12sDiskTableOfI22sMissionLightmapParamsE5tableE", "sMissionLightmapParams", 40, 1, fields193);
static const sDiskField fields194[] = {
   {16, 17, kDisk32, 0},
};
TABLE(194, "_ZN12sDiskTableOfI20sMissionRenderParamsE5tableE", "sMissionRenderParams", 84, 1, fields194);
static const sDiskField fields195[] = {
   {0, 31, kDisk32, 0},
};
TABLE(195, "_ZN12sDiskTableOfI14sMissionSkyObjE5tableE", "sMissionSkyObj", 124, 1, fields195);
TABLE(196, "_ZN12sDiskTableOfI18sMissionSongParamsE5tableE", "sMissionSongParams", 32, 0, 0);
static const sDiskField fields197[] = {
   {0, 5, kDisk32, 0},
};
TABLE(197, "_ZN12sDiskTableOfI15sMissionStarObjE5tableE", "sMissionStarObj", 20, 1, fields197);
static const sDiskField fields198[] = {
   {0, 13, kDisk32, 0}, {84, 3, kDisk32, 0},
};
TABLE(198, "_ZN12sDiskTableOfI15sMissionWeatherE5tableE", "sMissionWeather", 96, 2, fields198);
static const sDiskField fields199[] = {
   {0, 5, kDisk32, 0},
};
TABLE(199, "_ZN12sDiskTableOfI14sMissLoopStateE5tableE", "sMissLoopState", 20, 1, fields199);
TABLE(200, "_ZN12sDiskTableOfI16sMotActorTagListE5tableE", "sMotActorTagList", 800, 0, 0);
static const sDiskField fields201[] = {
   {0, 30, kDisk32, 0}, {123, 17, kDisk32, 0},
};
TABLE(201, "DiskTable_sMotionDisk32", "sMotionDisk32", 191, 2, fields201);
static const sDiskField fields202[] = {
   {0, 2, kDisk64, 0}, {16, 11, kDisk32, 0}, {60, 1, kDisk64, 0}, {68, 16, kDisk32, 0},
   {135, 1, kDisk32, 0}, {139, 1, kDisk64, 0}, {147, 10, kDisk32, 0}, {187, 1, kDisk64, 0},
   {195, 2, kDisk32, 0}, {203, 1, kDisk64, 0}, {211, 1, kDisk32, 0},
};
TABLE(202, "DiskTable_sMotionDisk64", "sMotionDisk64", 215, 11, fields202);
static const sDiskField fields203[] = {
   {0, 3, kDisk32, 0}, {12, 3, kDisk16, 0}, {18, 2, kDisk32, 0}, {26, 3, kDisk16, 0},
   {32, 3, kDisk32, 0},
};
TABLE(203, "_ZN12sDiskTableOfI11sMotorStateE5tableE", "sMotorState", 44, 5, fields203);
static const sDiskField fields204[] = {
   {0, 2, kDisk32, 0},
};
TABLE(204, "_ZN12sDiskTableOfI14sMotPhysLimitsE5tableE", "sMotPhysLimits", 8, 1, fields204);
static const sDiskField fields205[] = {
   {0, 1, kDisk32, 0}, {4, 2, kDisk16, 0}, {8, 4, kDisk32, 0},
};
TABLE(205, "_ZN12sDiskTableOfI9sMotStuffE5tableE", "sMotStuff", 24, 3, fields205);
static const sDiskField fields206[] = {
   {0, 1, kDisk32, 0},
};
TABLE(206, "_ZN12sDiskTableOfI11sMotSwizzleE5tableE", "sMotSwizzle", 20, 1, fields206);
static const sDiskField fields207[] = {
   {0, 6, kDisk32, 0},
};
TABLE(207, "_ZN12sDiskTableOfI19sMPlayerLimbOffsetsE5tableE", "sMPlayerLimbOffsets", 24, 1, fields207);
static const sDiskField fields208[] = {
   {0, 1, kDisk32, 0}, {16, 1, kDisk32, 0},
};
TABLE(208, "_ZN12sDiskTableOfI10sNetPlayerE5tableE", "sNetPlayer", 56, 2, fields208);
static const sDiskField fields209[] = {
   {0, 6, kDisk32, 0},
};
TABLE(209, "_ZN12sDiskTableOfI15sObjCreateParamE5tableE", "sObjCreateParam", 24, 1, fields209);
static const sDiskField fields210[] = {
   {0, 6, kDisk32, 0},
};
TABLE(210, "_ZN12sDiskTableOfI13sObjMoveParamE5tableE", "sObjMoveParam", 24, 1, fields210);
TABLE(211, "_ZN12sDiskTableOfI12sOldFrobInfoE5tableE", "sOldFrobInfo", 4, 0, 0);
static const sDiskField fields212[] = {
   {1, 1, kDisk16, 0},
};
TABLE(212, "_ZN12sDiskTableOfI11sOldKeyInfoE5tableE", "sOldKeyInfo", 4, 1, fields212);
static const sDiskField fields213[] = {
   {72, 7, kDisk32, 0}, {104, 1, kDisk32, 0}, {152, 6, kDisk32, 0}, {200, 6, kDisk32, 0},
   {232, 17, kDisk32, 0}, {324, 4, kDisk32, 0}, {356, 14, kDisk32, 0},
};
TABLE(213, "_ZN12sDiskTableOfI17sOpsParticleGroupE5tableE", "sOpsParticleGroup", 416, 7, fields213);
static const sDiskField fields214[] = {
   {0, 4, kDisk32, 0},
};
TABLE(214, "_ZN12sDiskTableOfI23sParticleAttachLinkDataE5tableE", "sParticleAttachLinkData", 16, 1, fields214);
static const sDiskField fields215[] = {
   {0, 2, kDisk32, 0},
};
TABLE(215, "_ZN12sDiskTableOfI9sPermeateE5tableE", "sPermeate", 8, 1, fields215);
static const sDiskField fields216[] = {
   {0, 3, kDisk32, 0},
};
TABLE(216, "_ZN12sDiskTableOfI15sPhysAttachDataE5tableE", "sPhysAttachData", 12, 1, fields216);
static const sDiskField fields217[] = {
   {0, 2, kDisk32, 0},
};
TABLE(217, "_ZN12sDiskTableOfI16sPhysExplodePropE5tableE", "sPhysExplodeProp", 8, 1, fields217);
static const sDiskField fields218[] = {
   {0, 7, kDisk32, 0},
};
TABLE(218, "_ZN12sDiskTableOfI15sPhysPPlatePropE5tableE", "sPhysPPlateProp", 28, 1, fields218);
static const sDiskField fields219[] = {
   {0, 3, kDisk32, 0},
};
TABLE(219, "_ZN12sDiskTableOfI13sPhysRopePropE5tableE", "sPhysRopeProp", 12, 1, fields219);
static const sDiskField fields220[] = {
   {0, 1, kDisk32, 0}, {4, 2, kDisk16, 0}, {12, 1, kDisk32, 0}, {16, 2, kDisk16, 0},
   {24, 1, kDisk32, 0}, {28, 2, kDisk16, 0},
};
TABLE(220, "_ZN12sDiskTableOfI8sPickCfgE5tableE", "sPickCfg", 36, 6, fields220);
static const sDiskField fields221[] = {
   {4, 3, kDisk32, 0},
};
TABLE(221, "_ZN12sDiskTableOfI10sPickStateE5tableE", "sPickState", 16, 1, fields221);
static const sDiskField fields222[] = {
   {0, 1, kDisk32, 0}, {36, 6, kDisk32, 0}, {60, 3, kDisk16, 0}, {68, 1, kDisk32, 0},
};
TABLE(222, "_ZN12sDiskTableOfI14sPlayerGunDescE5tableE", "sPlayerGunDesc", 72, 4, fields222);
static const sDiskField fields223[] = {
   {0, 2, kDisk32, 0},
};
TABLE(223, "_ZN12sDiskTableOfI10sPointBiasE5tableE", "sPointBias", 8, 1, fields223);
static const sDiskField fields224[] = {
   {0, 3, kDisk16, 0}, {8, 3, kDisk32, 0},
};
TABLE(224, "_ZN12sDiskTableOfI19sPortalLightMapDiskE5tableE", "sPortalLightMapDisk", 20, 2, fields224);
static const sDiskField fields225[] = {
   {0, 6, kDisk32, 0}, {24, 2, kDisk16, 0}, {30, 1, kDisk16, 0}, {32, 4, kDisk32, 0},
};
TABLE(225, "_ZN12sDiskTableOfI34sPortalPolygonRenderInfoDiskLegacyE5tableE", "sPortalPolygonRenderInfoDiskLegacy", 48, 4, fields225);
static const sDiskField fields226[] = {
   {0, 1, kDisk32, 0}, {4, 1, kDisk16, 0},
};
TABLE(226, "_ZN12sDiskTableOfI11sProjectileE5tableE", "sProjectile", 6, 2, fields226);
static const sDiskField fields227[] = {
   {0, 2, kDisk32, 0},
};
TABLE(227, "_ZN12sDiskTableOfI15sProjectileDataE5tableE", "sProjectileData", 8, 1, fields227);
TABLE(228, "_ZN12sDiskTableOfI13sPropAddParamE5tableE", "sPropAddParam", 32, 0, 0);
static const sDiskField fields229[] = {
   {0, 3, kDisk32, 0}, {12, 5, kDisk16, 0},
};
TABLE(229, "_ZN12sDiskTableOfI8sPropPosE5tableE", "sPropPos", 24, 2, fields229);
TABLE(230, "_ZN12sDiskTableOfI13sPropRemParamE5tableE", "sPropRemParam", 32, 0, 0);
static const sDiskField fields231[] = {
   {28, 2, kDisk16, 0},
};
TABLE(231, "_ZN12sDiskTableOfI10sQVarParamE5tableE", "sQVarParam", 32, 1, fields231);
static const sDiskField fields232[] = {
   {0, 7, kDisk32, 0},
};
TABLE(232, "_ZN12sDiskTableOfI10sReceptronE5tableE", "sReceptron", 60, 1, fields232);
static const sDiskField fields233[] = {
   {0, 6, kDisk32, 0},
};
TABLE(233, "_ZN12sDiskTableOfI15sRemoteGhostTagE5tableE", "sRemoteGhostTag", 24, 1, fields233);
static const sDiskField fields234[] = {
   {1024, 1, kDisk32, 0},
};
TABLE(234, "_ZN12sDiskTableOfI13sSaveGameDescE5tableE", "sSaveGameDesc", 1028, 1, fields234);
static const sDiskField fields235[] = {
   {0, 10, kDisk32, 0},
};
TABLE(235, "_ZN12sDiskTableOfI21sScalarMultiLightDiskE5tableE", "sScalarMultiLightDisk", 40, 1, fields235);
static const sDiskField fields236[] = {
   {32, 2, kDisk32, 0},
};
TABLE(236, "_ZN12sDiskTableOfI10sScaleElemE5tableE", "sScaleElem", 40, 1, fields236);
static const sDiskField fields237[] = {
   {2, 3, kDisk16, 0},
};
TABLE(237, "_ZN12sDiskTableOfI17sSchemaLoopParamsE5tableE", "sSchemaLoopParams", 8, 1, fields237);
static const sDiskField fields238[] = {
   {0, 5, kDisk32, 0},
};
TABLE(238, "_ZN12sDiskTableOfI17sSchemaPlayParamsE5tableE", "sSchemaPlayParams", 20, 1, fields238);
static const sDiskField fields239[] = {
   {128, 1, kDisk32, 0},
};
TABLE(239, "_ZN12sDiskTableOfI11sScriptPropE5tableE", "sScriptProp", 132, 1, fields239);
TABLE(240, "_ZN12sDiskTableOfI14sSetModelParamE5tableE", "sSetModelParam", 32, 0, 0);
static const sDiskField fields241[] = {
   {0, 2, kDisk32, 0},
};
TABLE(241, "_ZN12sDiskTableOfI8sSimTimeE5tableE", "sSimTime", 8, 1, fields241);
static const sDiskField fields242[] = {
   {0, 1, kDisk32, 0}, {4, 3, kDisk16, 0}, {12, 5, kDisk32, 0},
};
TABLE(242, "_ZN12sDiskTableOfI11sSingleDataE5tableE", "sSingleData", 32, 3, fields242);
static const sDiskField fields243[] = {
   {0, 1, kDisk32, 0},
};
TABLE(243, "_ZN12sDiskTableOfI8sSkyModeE5tableE", "sSkyMode", 4, 1, fields243);
static const sDiskField fields244[] = {
   {32, 1, kDisk32, 0},
};
TABLE(244, "_ZN12sDiskTableOfI14sSongEventInfoE5tableE", "sSongEventInfo", 36, 1, fields244);
static const sDiskField fields245[] = {
   {0, 2, kDisk32, 0},
};
TABLE(245, "_ZN12sDiskTableOfI13sSongGotoInfoE5tableE", "sSongGotoInfo", 8, 1, fields245);
TABLE(246, "_ZN12sDiskTableOfI9sSongInfoE5tableE", "sSongInfo", 32, 0, 0);
static const sDiskField fields247[] = {
   {0, 4, kDisk32, 0}, {48, 1, kDisk32, 0},
};
TABLE(247, "_ZN12sDiskTableOfI20sSongPlayerSaveStateE5tableE", "sSongPlayerSaveState", 84, 2, fields247);
TABLE(248, "_ZN12sDiskTableOfI15sSongSampleInfoE5tableE", "sSongSampleInfo", 32, 0, 0);
static const sDiskField fields249[] = {
   {32, 2, kDisk32, 0},
};
TABLE(249, "_ZN12sDiskTableOfI16sSongSectionInfoE5tableE", "sSongSectionInfo", 40, 1, fields249);
static const sDiskField fields250[] = {
   {0, 1, kDisk32, 0}, {4, 6, kDisk16, 0}, {16, 6, kDisk32, 0},
};
TABLE(250, "_ZN12sDiskTableOfI6sSparkE5tableE", "sSpark", 40, 3, fields250);
static const sDiskField fields251[] = {
   {0, 1, kDisk32, 0}, {8, 1, kDisk64, 0}, {16, 4, kDisk32, 0},
};
TABLE(251, "_ZN12sDiskTableOfI11sSpeechPropE5tableE", "sSpeechProp", 32, 3, fields251);
static const sDiskField fields252[] = {
   {0, 3, kDisk32, 0},
};
TABLE(252, "_ZN12sDiskTableOfI17sSpoofDamageParamE5tableE", "sSpoofDamageParam", 12, 1, fields252);
static const sDiskField fields253[] = {
   {0, 2, kDisk32, 0},
};
TABLE(253, "_ZN12sDiskTableOfI13sStimMsgParamE5tableE", "sStimMsgParam", 32, 1, fields253);
static const sDiskField fields254[] = {
   {0, 3, kDisk32, 0},
};
TABLE(254, "_ZN12sDiskTableOfI15sStimSourceDataE5tableE", "sStimSourceData", 12, 1, fields254);
static const sDiskField fields255[] = {
   {0, 3, kDisk32, 0},
};
TABLE(255, "_ZN12sDiskTableOfI15sStimSourceDescE5tableE", "sStimSourceDesc", 76, 1, fields255);
static const sDiskField fields256[] = {
   {0, 3, kDisk32, 0},
};
TABLE(256, "_ZN12sDiskTableOfI12sStimTriggerE5tableE", "sStimTrigger", 12, 1, fields256);
static const sDiskField fields257[] = {
   {16, 2, kDisk32, 0},
};
TABLE(257, "_ZN12sDiskTableOfI15sStimulateParamE5tableE", "sStimulateParam", 24, 1, fields257);
static const sDiskField fields258[] = {
   {33, 1, kDisk32, 0},
};
TABLE(258, "_ZN12sDiskTableOfI15sSuspiciousInfoE5tableE", "sSuspiciousInfo", 37, 1, fields258);
static const sDiskField fields259[] = {
   {0, 35, kDisk32, 0},
};
TABLE(259, "_ZN12sDiskTableOfI21st_ParticleLaunchInfoE5tableE", "st_ParticleLaunchInfo", 140, 1, fields259);
static const sDiskField fields260[] = {
   {0, 2, kDisk32, 0},
};
TABLE(260, "_ZN12sDiskTableOfI10sTagDBDataE5tableE", "sTagDBData", 8, 1, fields260);
static const sDiskField fields261[] = {
   {0, 2, kDisk32, 0},
};
TABLE(261, "_ZN12sDiskTableOfI8sTagInfoE5tableE", "sTagInfo", 8, 1, fields261);
static const sDiskField fields262[] = {
   {0, 4, kDisk32, 0},
};
TABLE(262, "_ZN12sDiskTableOfI12sTerrainPathE5tableE", "sTerrainPath", 16, 1, fields262);
TABLE(263, "_ZN12sDiskTableOfI14sThemeSaveLoadE5tableE", "sThemeSaveLoad", 32, 0, 0);
static const sDiskField fields264[] = {
   {0, 4, kDisk32, 0},
};
TABLE(264, "_ZN12sDiskTableOfI12sTweqControlE5tableE", "sTweqControl", 16, 1, fields264);
static const sDiskField fields265[] = {
   {4, 2, kDisk16, 0}, {8, 1, kDisk32, 0}, {28, 6, kDisk32, 0},
};
TABLE(265, "_ZN12sDiskTableOfI18sTweqEmitterConfigE5tableE", "sTweqEmitterConfig", 52, 3, fields265);
static const sDiskField fields266[] = {
   {4, 2, kDisk16, 0}, {12, 2, kDisk16, 0}, {16, 3, kDisk32, 0}, {32, 2, kDisk16, 0},
   {36, 3, kDisk32, 0}, {52, 2, kDisk16, 0}, {56, 3, kDisk32, 0}, {72, 2, kDisk16, 0},
   {76, 3, kDisk32, 0}, {92, 2, kDisk16, 0}, {96, 3, kDisk32, 0}, {112, 2, kDisk16, 0},
   {116, 3, kDisk32, 0},
};
TABLE(266, "_ZN12sDiskTableOfI17sTweqJointsConfigE5tableE", "sTweqJointsConfig", 132, 13, fields266);
static const sDiskField fields267[] = {
   {0, 14, kDisk16, 0},
};
TABLE(267, "_ZN12sDiskTableOfI16sTweqJointsStateE5tableE", "sTweqJointsState", 28, 1, fields267);
static const sDiskField fields268[] = {
   {4, 2, kDisk16, 0}, {12, 2, kDisk16, 0}, {16, 3, kDisk32, 0},
};
TABLE(268, "_ZN12sDiskTableOfI15sTweqLockConfigE5tableE", "sTweqLockConfig", 32, 3, fields268);
static const sDiskField fields269[] = {
   {0, 2, kDisk16, 0}, {4, 2, kDisk32, 0},
};
TABLE(269, "_ZN12sDiskTableOfI14sTweqLockStateE5tableE", "sTweqLockState", 12, 2, fields269);
static const sDiskField fields270[] = {
   {4, 2, kDisk16, 0},
};
TABLE(270, "_ZN12sDiskTableOfI17sTweqModelsConfigE5tableE", "sTweqModelsConfig", 104, 1, fields270);
static const sDiskField fields271[] = {
   {4, 2, kDisk16, 0},
};
TABLE(271, "_ZN12sDiskTableOfI17sTweqSimpleConfigE5tableE", "sTweqSimpleConfig", 8, 1, fields271);
static const sDiskField fields272[] = {
   {0, 4, kDisk16, 0},
};
TABLE(272, "_ZN12sDiskTableOfI16sTweqSimpleStateE5tableE", "sTweqSimpleState", 8, 1, fields272);
static const sDiskField fields273[] = {
   {4, 2, kDisk16, 0}, {8, 9, kDisk32, 0},
};
TABLE(273, "_ZN12sDiskTableOfI17sTweqVectorConfigE5tableE", "sTweqVectorConfig", 48, 2, fields273);
static const sDiskField fields274[] = {
   {0, 8, kDisk16, 0},
};
TABLE(274, "_ZN12sDiskTableOfI16sTweqVectorStateE5tableE", "sTweqVectorState", 16, 1, fields274);
static const sDiskField fields275[] = {
   {0, 2, kDisk32, 0},
};
TABLE(275, "_ZN12sDiskTableOfI14sVantagePtPropE5tableE", "sVantagePtProp", 8, 1, fields275);
static const sDiskField fields276[] = {
   {0, 8192, kDisk32, 0},
};
TABLE(276, "_ZN12sDiskTableOfI8sVisitedE5tableE", "sVisited", 32768, 1, fields276);
static const sDiskField fields277[] = {
   {0, 512, kDisk32, 0},
};
TABLE(277, "_ZN12sDiskTableOfI14sVisitedLegacyE5tableE", "sVisitedLegacy", 2048, 1, fields277);
static const sDiskField fields278[] = {
   {0, 1, kDisk32, 0},
};
TABLE(278, "_ZN12sDiskTableOfI10sVoiceDataE5tableE", "sVoiceData", 4, 1, fields278);
static const sDiskField fields279[] = {
   {4, 1, kDisk32, 0}, {12, 1, kDisk32, 0}, {20, 1, kDisk32, 0}, {28, 1, kDisk32, 0},
};
TABLE(279, "_ZN12sDiskTableOfI11sWaterBanksE5tableE", "sWaterBanks", 32, 4, fields279);
static const sDiskField fields280[] = {
   {4, 1, kDisk32, 0},
};
TABLE(280, "_ZN12sDiskTableOfI10sWaterRGBAE5tableE", "sWaterRGBA", 8, 1, fields280);
static const sDiskField fields281[] = {
   {0, 6, kDisk32, 0},
};
TABLE(281, "_ZN12sDiskTableOfI15sWeakPointParamE5tableE", "sWeakPointParam", 24, 1, fields281);
static const sDiskField fields282[] = {
   {0, 14, kDisk32, 0},
};
TABLE(282, "_ZN12sDiskTableOfI13sWeaponOffsetE5tableE", "sWeaponOffset", 56, 1, fields282);
static const sDiskField fields283[] = {
   {0, 4, kDisk32, 0},
};
TABLE(283, "_ZN12sDiskTableOfI8sWeatherE5tableE", "sWeather", 16, 1, fields283);
static const sDiskField fields284[] = {
   {0, 8, kDisk32, 0}, {32, 2, kDisk16, 0}, {36, 4, kDisk32, 0},
};
TABLE(284, "_ZN12sDiskTableOfI20sWRExtRenderInfoDiskE5tableE", "sWRExtRenderInfoDisk", 52, 3, fields284);
static const sDiskField fields285[] = {
   {12, 3, kDisk32, 0},
};
TABLE(285, "_ZN12sDiskTableOfI18TagFileBlockHeaderE5tableE", "TagFileBlockHeader", 24, 1, fields285);
static const sDiskField fields286[] = {
   {0, 3, kDisk32, 0},
};
TABLE(286, "_ZN12sDiskTableOfI13TagFileHeaderE5tableE", "TagFileHeader", 272, 1, fields286);
static const sDiskField fields287[] = {
   {12, 2, kDisk32, 0},
};
TABLE(287, "_ZN12sDiskTableOfI13TagTableEntryE5tableE", "TagTableEntry", 20, 1, fields287);
static const sDiskField fields288[] = {
   {0, 67, kDisk32, 0},
};
TABLE(288, "_ZN12sDiskTableOfI5torsoE5tableE", "torso", 268, 1, fields288);
static const sDiskField fields289[] = {
   {0, 4, kDisk32, 0},
};
TABLE(289, "_ZN12sDiskTableOfI6tPlaneE5tableE", "tPlane", 16, 1, fields289);
static const sDiskField fields290[] = {
   {0, 1, kDisk32, 0},
};
TABLE(290, "_ZN12sDiskTableOfI9true_boolE5tableE", "true_bool", 4, 1, fields290);

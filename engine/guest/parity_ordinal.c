// Independent Windows 11 reference pairs. A missing optional pair is allowed
// only if *both* lookups fail. Never invoke an unverified function pointer.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>

typedef struct { WORD ordinal; const char *name; int optional; } Pair;
#define PAIR(i, n) { i, #n, 0 }
#define OPTIONAL_PAIR(i, n) { i, #n, 1 }

static const Pair oleaut32_pairs[] = {
    PAIR(2, SysAllocString), PAIR(3, SysReAllocString), PAIR(4, SysAllocStringLen), PAIR(5, SysReAllocStringLen),
    PAIR(6, SysFreeString), PAIR(7, SysStringLen), PAIR(8, VariantInit), PAIR(9, VariantClear),
    PAIR(10, VariantCopy), PAIR(11, VariantCopyInd), PAIR(12, VariantChangeType),
    PAIR(13, VariantTimeToDosDateTime), PAIR(14, DosDateTimeToVariantTime), PAIR(15, SafeArrayCreate),
    PAIR(16, SafeArrayDestroy), PAIR(17, SafeArrayGetDim), PAIR(18, SafeArrayGetElemsize),
    PAIR(19, SafeArrayGetUBound), PAIR(20, SafeArrayGetLBound), PAIR(21, SafeArrayLock),
    PAIR(22, SafeArrayUnlock), PAIR(23, SafeArrayAccessData), PAIR(24, SafeArrayUnaccessData),
    PAIR(25, SafeArrayGetElement), PAIR(26, SafeArrayPutElement), PAIR(27, SafeArrayCopy), PAIR(28, DispGetParam),
    PAIR(29, DispGetIDsOfNames), PAIR(30, DispInvoke), PAIR(31, CreateDispTypeInfo), PAIR(32, CreateStdDispatch),
    PAIR(33, RegisterActiveObject), PAIR(34, RevokeActiveObject), PAIR(35, GetActiveObject),
    PAIR(36, SafeArrayAllocDescriptor), PAIR(37, SafeArrayAllocData), PAIR(38, SafeArrayDestroyDescriptor),
    PAIR(39, SafeArrayDestroyData), PAIR(40, SafeArrayRedim), PAIR(41, SafeArrayAllocDescriptorEx),
    PAIR(42, SafeArrayCreateEx), PAIR(43, SafeArrayCreateVectorEx), PAIR(44, SafeArraySetRecordInfo),
    PAIR(45, SafeArrayGetRecordInfo), PAIR(46, VarParseNumFromStr), PAIR(47, VarNumFromParseNum),
    PAIR(48, VarI2FromUI1), PAIR(49, VarI2FromI4), PAIR(50, VarI2FromR4), PAIR(51, VarI2FromR8),
    PAIR(52, VarI2FromCy), PAIR(53, VarI2FromDate), PAIR(54, VarI2FromStr), PAIR(55, VarI2FromDisp),
    PAIR(56, VarI2FromBool), PAIR(57, SafeArraySetIID), PAIR(58, VarI4FromUI1), PAIR(59, VarI4FromI2),
    PAIR(60, VarI4FromR4), PAIR(61, VarI4FromR8), PAIR(62, VarI4FromCy), PAIR(63, VarI4FromDate),
    PAIR(64, VarI4FromStr), PAIR(65, VarI4FromDisp), PAIR(66, VarI4FromBool), PAIR(67, SafeArrayGetIID),
    PAIR(68, VarR4FromUI1), PAIR(69, VarR4FromI2), PAIR(70, VarR4FromI4), PAIR(71, VarR4FromR8),
    PAIR(72, VarR4FromCy), PAIR(73, VarR4FromDate), PAIR(74, VarR4FromStr), PAIR(75, VarR4FromDisp),
    PAIR(76, VarR4FromBool), PAIR(77, SafeArrayGetVartype), PAIR(78, VarR8FromUI1), PAIR(79, VarR8FromI2),
    PAIR(80, VarR8FromI4), PAIR(81, VarR8FromR4), PAIR(82, VarR8FromCy), PAIR(83, VarR8FromDate),
    PAIR(84, VarR8FromStr), PAIR(85, VarR8FromDisp), PAIR(86, VarR8FromBool), PAIR(87, VarFormat),
    PAIR(88, VarDateFromUI1), PAIR(89, VarDateFromI2), PAIR(90, VarDateFromI4), PAIR(91, VarDateFromR4),
    PAIR(92, VarDateFromR8), PAIR(93, VarDateFromCy), PAIR(94, VarDateFromStr), PAIR(95, VarDateFromDisp),
    PAIR(96, VarDateFromBool), PAIR(97, VarFormatDateTime), PAIR(98, VarCyFromUI1), PAIR(99, VarCyFromI2),
    PAIR(100, VarCyFromI4), PAIR(101, VarCyFromR4), PAIR(102, VarCyFromR8), PAIR(103, VarCyFromDate),
    PAIR(104, VarCyFromStr), PAIR(105, VarCyFromDisp), PAIR(106, VarCyFromBool), PAIR(107, VarFormatNumber),
    PAIR(108, VarBstrFromUI1), PAIR(109, VarBstrFromI2), PAIR(110, VarBstrFromI4), PAIR(111, VarBstrFromR4),
    PAIR(112, VarBstrFromR8), PAIR(113, VarBstrFromCy), PAIR(114, VarBstrFromDate), PAIR(115, VarBstrFromDisp),
    PAIR(116, VarBstrFromBool), PAIR(117, VarFormatPercent), PAIR(118, VarBoolFromUI1), PAIR(119, VarBoolFromI2),
    PAIR(120, VarBoolFromI4), PAIR(121, VarBoolFromR4), PAIR(122, VarBoolFromR8), PAIR(123, VarBoolFromDate),
    PAIR(124, VarBoolFromCy), PAIR(125, VarBoolFromStr), PAIR(126, VarBoolFromDisp), PAIR(127, VarFormatCurrency),
    PAIR(128, VarWeekdayName), PAIR(129, VarMonthName), PAIR(130, VarUI1FromI2), PAIR(131, VarUI1FromI4),
    PAIR(132, VarUI1FromR4), PAIR(133, VarUI1FromR8), PAIR(134, VarUI1FromCy), PAIR(135, VarUI1FromDate),
    PAIR(136, VarUI1FromStr), PAIR(137, VarUI1FromDisp), PAIR(138, VarUI1FromBool),
    PAIR(139, VarFormatFromTokens), PAIR(140, VarTokenizeFormatString), PAIR(141, VarAdd), PAIR(142, VarAnd),
    PAIR(143, VarDiv), PAIR(146, DispCallFunc), PAIR(147, VariantChangeTypeEx), PAIR(148, SafeArrayPtrOfIndex),
    PAIR(149, SysStringByteLen), PAIR(150, SysAllocStringByteLen), PAIR(152, VarEqv), PAIR(153, VarIdiv),
    PAIR(154, VarImp), PAIR(155, VarMod), PAIR(156, VarMul), PAIR(157, VarOr), PAIR(158, VarPow),
    PAIR(159, VarSub), PAIR(160, CreateTypeLib), PAIR(161, LoadTypeLib), PAIR(162, LoadRegTypeLib),
    PAIR(163, RegisterTypeLib), PAIR(164, QueryPathOfRegTypeLib), PAIR(165, LHashValOfNameSys),
    PAIR(166, LHashValOfNameSysA), PAIR(167, VarXor), PAIR(168, VarAbs), PAIR(169, VarFix),
    PAIR(170, OaBuildVersion), PAIR(171, ClearCustData), PAIR(172, VarInt), PAIR(173, VarNeg), PAIR(174, VarNot),
    PAIR(175, VarRound), PAIR(176, VarCmp), PAIR(177, VarDecAdd), PAIR(178, VarDecDiv), PAIR(179, VarDecMul),
    PAIR(180, CreateTypeLib2), PAIR(181, VarDecSub), PAIR(182, VarDecAbs), PAIR(183, LoadTypeLibEx),
    PAIR(184, SystemTimeToVariantTime), PAIR(185, VariantTimeToSystemTime), PAIR(186, UnRegisterTypeLib),
    PAIR(187, VarDecFix), PAIR(188, VarDecInt), PAIR(189, VarDecNeg), PAIR(190, VarDecFromUI1),
    PAIR(191, VarDecFromI2), PAIR(192, VarDecFromI4), PAIR(193, VarDecFromR4), PAIR(194, VarDecFromR8),
    PAIR(195, VarDecFromDate), PAIR(196, VarDecFromCy), PAIR(197, VarDecFromStr), PAIR(198, VarDecFromDisp),
    PAIR(199, VarDecFromBool), PAIR(200, GetErrorInfo), PAIR(201, SetErrorInfo), PAIR(202, CreateErrorInfo),
    PAIR(203, VarDecRound), PAIR(204, VarDecCmp), PAIR(205, VarI2FromI1), PAIR(206, VarI2FromUI2),
    PAIR(207, VarI2FromUI4), PAIR(208, VarI2FromDec), PAIR(209, VarI4FromI1), PAIR(210, VarI4FromUI2),
    PAIR(211, VarI4FromUI4), PAIR(212, VarI4FromDec), PAIR(213, VarR4FromI1), PAIR(214, VarR4FromUI2),
    PAIR(215, VarR4FromUI4), PAIR(216, VarR4FromDec), PAIR(217, VarR8FromI1), PAIR(218, VarR8FromUI2),
    PAIR(219, VarR8FromUI4), PAIR(220, VarR8FromDec), PAIR(221, VarDateFromI1), PAIR(222, VarDateFromUI2),
    PAIR(223, VarDateFromUI4), PAIR(224, VarDateFromDec), PAIR(225, VarCyFromI1), PAIR(226, VarCyFromUI2),
    PAIR(227, VarCyFromUI4), PAIR(228, VarCyFromDec), PAIR(229, VarBstrFromI1), PAIR(230, VarBstrFromUI2),
    PAIR(231, VarBstrFromUI4), PAIR(232, VarBstrFromDec), PAIR(233, VarBoolFromI1), PAIR(234, VarBoolFromUI2),
    PAIR(235, VarBoolFromUI4), PAIR(236, VarBoolFromDec), PAIR(237, VarUI1FromI1), PAIR(238, VarUI1FromUI2),
    PAIR(239, VarUI1FromUI4), PAIR(240, VarUI1FromDec), PAIR(241, VarDecFromI1), PAIR(242, VarDecFromUI2),
    PAIR(243, VarDecFromUI4), PAIR(244, VarI1FromUI1), PAIR(245, VarI1FromI2), PAIR(246, VarI1FromI4),
    PAIR(247, VarI1FromR4), PAIR(248, VarI1FromR8), PAIR(249, VarI1FromDate), PAIR(250, VarI1FromCy),
    PAIR(251, VarI1FromStr), PAIR(252, VarI1FromDisp), PAIR(253, VarI1FromBool), PAIR(254, VarI1FromUI2),
    PAIR(255, VarI1FromUI4), PAIR(256, VarI1FromDec), PAIR(257, VarUI2FromUI1), PAIR(258, VarUI2FromI2),
    PAIR(259, VarUI2FromI4), PAIR(260, VarUI2FromR4), PAIR(261, VarUI2FromR8), PAIR(262, VarUI2FromDate),
    PAIR(263, VarUI2FromCy), PAIR(264, VarUI2FromStr), PAIR(265, VarUI2FromDisp), PAIR(266, VarUI2FromBool),
    PAIR(267, VarUI2FromI1), PAIR(268, VarUI2FromUI4), PAIR(269, VarUI2FromDec), PAIR(270, VarUI4FromUI1),
    PAIR(271, VarUI4FromI2), PAIR(272, VarUI4FromI4), PAIR(273, VarUI4FromR4), PAIR(274, VarUI4FromR8),
    PAIR(275, VarUI4FromDate), PAIR(276, VarUI4FromCy), PAIR(277, VarUI4FromStr), PAIR(278, VarUI4FromDisp),
    PAIR(279, VarUI4FromBool), PAIR(280, VarUI4FromI1), PAIR(281, VarUI4FromUI2), PAIR(282, VarUI4FromDec),
    PAIR(283, BSTR_UserSize), PAIR(284, BSTR_UserMarshal), PAIR(285, BSTR_UserUnmarshal),
    PAIR(286, BSTR_UserFree), PAIR(287, VARIANT_UserSize), PAIR(288, VARIANT_UserMarshal),
    PAIR(289, VARIANT_UserUnmarshal), PAIR(290, VARIANT_UserFree), PAIR(291, LPSAFEARRAY_UserSize),
    PAIR(292, LPSAFEARRAY_UserMarshal), PAIR(293, LPSAFEARRAY_UserUnmarshal), PAIR(294, LPSAFEARRAY_UserFree),
    OPTIONAL_PAIR(295, LPSAFEARRAY_Size), OPTIONAL_PAIR(296, LPSAFEARRAY_Marshal), OPTIONAL_PAIR(297, LPSAFEARRAY_Unmarshal),
    PAIR(298, VarDecCmpR8), PAIR(299, VarCyAdd), PAIR(303, VarCyMul), PAIR(304, VarCyMulI4), PAIR(305, VarCySub),
    PAIR(306, VarCyAbs), PAIR(307, VarCyFix), PAIR(308, VarCyInt), PAIR(309, VarCyNeg), PAIR(310, VarCyRound),
    PAIR(311, VarCyCmp), PAIR(312, VarCyCmpR8), PAIR(313, VarBstrCat), PAIR(314, VarBstrCmp), PAIR(315, VarR8Pow),
    PAIR(316, VarR4CmpR8), PAIR(317, VarR8Round), PAIR(318, VarCat), PAIR(319, VarDateFromUdateEx),
    PAIR(322, GetRecordInfoFromGuids), PAIR(323, GetRecordInfoFromTypeInfo),
    OPTIONAL_PAIR(325, SetVarConversionLocaleSetting), OPTIONAL_PAIR(326, GetVarConversionLocaleSetting),
    PAIR(327, SetOaNoCache), PAIR(329, VarCyMulI8), PAIR(330, VarDateFromUdate), PAIR(331, VarUdateFromDate),
    PAIR(332, GetAltMonthNames), PAIR(333, VarI8FromUI1), PAIR(334, VarI8FromI2), PAIR(335, VarI8FromR4),
    PAIR(336, VarI8FromR8), PAIR(337, VarI8FromCy), PAIR(338, VarI8FromDate), PAIR(339, VarI8FromStr),
    PAIR(340, VarI8FromDisp), PAIR(341, VarI8FromBool), PAIR(342, VarI8FromI1), PAIR(343, VarI8FromUI2),
    PAIR(344, VarI8FromUI4), PAIR(345, VarI8FromDec), PAIR(346, VarI2FromI8), PAIR(347, VarI2FromUI8),
    PAIR(348, VarI4FromI8), PAIR(349, VarI4FromUI8), PAIR(360, VarR4FromI8), PAIR(361, VarR4FromUI8),
    PAIR(362, VarR8FromI8), PAIR(363, VarR8FromUI8), PAIR(364, VarDateFromI8), PAIR(365, VarDateFromUI8),
    PAIR(366, VarCyFromI8), PAIR(367, VarCyFromUI8), PAIR(368, VarBstrFromI8), PAIR(369, VarBstrFromUI8),
    PAIR(370, VarBoolFromI8), PAIR(371, VarBoolFromUI8), PAIR(372, VarUI1FromI8), PAIR(373, VarUI1FromUI8),
    PAIR(374, VarDecFromI8), PAIR(375, VarDecFromUI8), PAIR(376, VarI1FromI8), PAIR(377, VarI1FromUI8),
    PAIR(378, VarUI2FromI8), PAIR(379, VarUI2FromUI8), PAIR(401, OleLoadPictureEx),
    OPTIONAL_PAIR(402, OleLoadPictureFileEx), PAIR(411, SafeArrayCreateVector), PAIR(412, SafeArrayCopyData),
    PAIR(413, VectorFromBstr), PAIR(414, BstrFromVector), PAIR(415, OleIconToCursor),
    PAIR(416, OleCreatePropertyFrameIndirect), PAIR(417, OleCreatePropertyFrame), PAIR(418, OleLoadPicture),
    PAIR(419, OleCreatePictureIndirect), PAIR(420, OleCreateFontIndirect), PAIR(421, OleTranslateColor),
    PAIR(422, OleLoadPictureFile), PAIR(423, OleSavePictureFile), PAIR(424, OleLoadPicturePath),
    PAIR(425, VarUI4FromI8), PAIR(426, VarUI4FromUI8), PAIR(427, VarI8FromUI8), PAIR(428, VarUI8FromI8),
    PAIR(429, VarUI8FromUI1), PAIR(430, VarUI8FromI2), PAIR(431, VarUI8FromR4), PAIR(432, VarUI8FromR8),
    PAIR(433, VarUI8FromCy), PAIR(434, VarUI8FromDate), PAIR(435, VarUI8FromStr), PAIR(436, VarUI8FromDisp),
    PAIR(437, VarUI8FromBool), PAIR(438, VarUI8FromI1), PAIR(439, VarUI8FromUI2), PAIR(440, VarUI8FromUI4),
    PAIR(441, VarUI8FromDec), PAIR(442, RegisterTypeLibForUser), PAIR(443, UnRegisterTypeLibForUser),
    OPTIONAL_PAIR(444, OaEnablePerUserTLibRegistration),
};

static const Pair shlwapi_pairs[] = {
    PAIR(1, ParseURLA), PAIR(2, ParseURLW), PAIR(7, SHAllocShared), PAIR(8, SHLockShared),
    PAIR(9, SHUnlockShared), PAIR(10, SHFreeShared), PAIR(12, SHCreateMemStream), PAIR(14, GetAcceptLanguagesA),
    PAIR(15, GetAcceptLanguagesW), PAIR(16, SHCreateThread), PAIR(29, IsCharSpaceW), PAIR(151, StrCmpNCA),
    PAIR(152, StrCmpNCW), PAIR(153, StrCmpNICA), PAIR(154, StrCmpNICW), PAIR(155, StrCmpCA), PAIR(156, StrCmpCW),
    PAIR(157, StrCmpICA), PAIR(158, StrCmpICW), PAIR(168, ConnectToConnectionPoint),
    PAIR(169, IUnknown_AtomicRelease), PAIR(172, IUnknown_GetWindow), PAIR(174, IUnknown_SetSite),
    PAIR(176, IUnknown_QueryService), PAIR(184, IStream_Read), PAIR(185, SHMessageBoxCheckA),
    PAIR(191, SHMessageBoxCheckW), PAIR(199, IUnknown_Set), PAIR(203, SHStripMneumonicA),
    PAIR(204, SHIsChildOrSelf), PAIR(212, IStream_Write), PAIR(213, IStream_Reset), PAIR(214, IStream_Size),
    PAIR(215, SHAnsiToUnicode), PAIR(217, SHUnicodeToAnsi), PAIR(219, QISearch), PAIR(225, SHStripMneumonicW),
    PAIR(256, IUnknown_GetSite), PAIR(276, WhichPlatform), PAIR(280, SHRegGetIntW), PAIR(345, SHAnsiToAnsi),
    PAIR(346, SHUnicodeToUnicode), PAIR(353, SHFormatDateTimeA), PAIR(354, SHFormatDateTimeW),
    PAIR(377, MLLoadLibraryA), PAIR(378, MLLoadLibraryW), PAIR(388, ShellMessageBoxW),
    PAIR(432, SHSendMessageBroadcastA), PAIR(433, SHSendMessageBroadcastW), PAIR(437, IsOS), PAIR(462, UrlFixupW),
    OPTIONAL_PAIR(467, SHRunIndirectRegClientCommand), PAIR(487, SHLoadIndirectString), PAIR(512, IStream_ReadPidl),
    PAIR(513, IStream_WritePidl), PAIR(515, SHGetViewStatePropertyBag), PAIR(553, IsInternetESCEnabled),
    OPTIONAL_PAIR(567, SHPropertyBag_ReadStrAlloc), PAIR(568, IStream_Copy), OPTIONAL_PAIR(570, SHPropertyBag_WriteBSTR),
    PAIR(596, IStream_ReadStr), PAIR(597, IStream_WriteStr), PAIR(615, SHCreateThreadWithHandle),
};

static const Pair shell32_pairs[] = {
    PAIR(2, SHChangeNotifyRegister), PAIR(3, SHDefExtractIconA), PAIR(4, SHChangeNotifyDeregister),
    PAIR(6, SHDefExtractIconW), OPTIONAL_PAIR(9, PifMgr_OpenProperties), OPTIONAL_PAIR(10, PifMgr_GetProperties),
    OPTIONAL_PAIR(11, PifMgr_SetProperties), OPTIONAL_PAIR(13, PifMgr_CloseProperties),
    OPTIONAL_PAIR(14, SHStartNetConnectionDialogW), PAIR(16, ILFindLastID), PAIR(17, ILRemoveLastID),
    PAIR(18, ILClone), PAIR(19, ILCloneFirst), PAIR(21, ILIsEqual), OPTIONAL_PAIR(22, DAD_DragEnterEx2),
    PAIR(23, ILIsParent), PAIR(24, ILFindChild), PAIR(25, ILCombine), PAIR(27, ILSaveToStream),
    PAIR(28, SHILCreateFromPath), PAIR(41, IsLFNDriveA), PAIR(42, IsLFNDriveW), PAIR(43, PathIsExe),
    PAIR(47, PathMakeUniqueName), PAIR(49, PathQualify), PAIR(51, PathResolve), PAIR(59, RestartDialog),
    PAIR(62, PickIconDlg), PAIR(63, GetFileNameFromBrowse), PAIR(64, DriveType), PAIR(66, IsNetDrive),
    PAIR(67, Shell_MergeMenus), PAIR(68, SHGetSetSettings), PAIR(71, Shell_GetImageLists),
    PAIR(72, Shell_GetCachedImageIndex), PAIR(73, SHShellFolderView_Message), PAIR(74, SHCreateStdEnumFmtEtc),
    PAIR(75, PathYetAnotherMakeUniqueName), PAIR(77, SHMapPIDLToSystemImageListIndex),
    OPTIONAL_PAIR(80, SHOpenPropSheetW), PAIR(83, CIDLData_CreateFromIDArray), PAIR(85, OpenRegStream),
    PAIR(88, SHDoDragDrop), PAIR(89, SHCloneSpecialIDList), PAIR(90, SHFindFiles), PAIR(92, PathGetShortPath),
    PAIR(98, SHGetRealIDL), PAIR(100, SHRestricted), PAIR(102, SHCoCreateInstance), PAIR(103, SignalFileOpen),
    PAIR(119, IsLFNDrive), PAIR(129, DAD_AutoScroll), PAIR(131, DAD_DragEnterEx), PAIR(132, DAD_DragLeave),
    PAIR(134, DAD_DragMove), PAIR(136, DAD_SetDragImage), PAIR(137, DAD_ShowDragImage),
    PAIR(147, SHCLSIDFromString), PAIR(149, SHFind_InitMenuPopup), PAIR(152, ILGetSize), PAIR(153, ILGetNext),
    PAIR(154, ILAppendID), PAIR(155, ILFree), PAIR(157, ILCreateFromPath), PAIR(162, SHSimpleIDListFromPath),
    PAIR(164, Win32DeleteFile), PAIR(165, SHCreateDirectory), PAIR(167, SHAddFromPropSheetExtArray),
    PAIR(168, SHCreatePropSheetExtArray), PAIR(169, SHDestroyPropSheetExtArray),
    PAIR(170, SHReplaceFromPropSheetExtArray), PAIR(171, PathCleanupSpec), PAIR(173, SHValidateUNC),
    PAIR(174, SHCreateShellFolderViewEx), PAIR(176, SHSetInstanceExplorer), PAIR(178, SHObjectProperties),
    PAIR(179, SHGetNewLinkInfoA), PAIR(180, SHGetNewLinkInfoW), PAIR(189, ILCreateFromPathA),
    PAIR(190, ILCreateFromPathW), PAIR(191, SHUpdateImageA), PAIR(192, SHUpdateImageW),
    PAIR(193, SHHandleUpdateImage), PAIR(195, SHFree), PAIR(196, SHAlloc), OPTIONAL_PAIR(231, SHSetFolderPathA),
    OPTIONAL_PAIR(232, SHSetFolderPathW), PAIR(239, PathIsSlowW), PAIR(240, PathIsSlowA),
    PAIR(245, SHTestTokenMembership), PAIR(256, SHCreateShellFolderView), PAIR(524, RealDriveType),
    PAIR(526, SHFlushSFCache), PAIR(644, SHChangeNotification_Lock), PAIR(645, SHChangeNotification_Unlock),
    PAIR(652, WriteCabinetState), PAIR(654, ReadCabinetState), PAIR(680, IsUserAnAdmin),
    OPTIONAL_PAIR(682, StgMakeUniqueName), PAIR(685, SHPropStgCreate), PAIR(688, SHPropStgReadMultiple),
    PAIR(689, SHPropStgWriteMultiple), PAIR(701, CDefFolderMenu_Create2), PAIR(709, SHGetSetFolderCustomSettings),
    PAIR(716, SHMultiFileProperties), PAIR(727, SHGetImageList), PAIR(730, RestartDialogEx),
    PAIR(743, SHCreateFileExtractIconW), PAIR(747, SHLimitInputEdit),
    OPTIONAL_PAIR(750, SHGetAttributesFromDataObject), PAIR(846, ILLoadFromStreamEx),
};

static const Pair d2d1_pairs[] = {
    PAIR(1, D2D1CreateFactory), PAIR(2, D2D1MakeRotateMatrix), PAIR(3, D2D1MakeSkewMatrix),
    PAIR(4, D2D1IsMatrixInvertible), PAIR(5, D2D1InvertMatrix), OPTIONAL_PAIR(6, D2D1ConvertColorSpace),
    PAIR(7, D2D1CreateDevice), PAIR(8, D2D1CreateDeviceContext), PAIR(9, D2D1SinCos), PAIR(10, D2D1Tan),
    PAIR(11, D2D1Vec3Length), PAIR(12, D2D1ComputeMaximumScaleFactor),
    OPTIONAL_PAIR(13, D2D1GetGradientMeshInteriorPointsFromCoonsPatch),
};

static const Pair xaudio2_8_pairs[] = {
    PAIR(1, XAudio2Create), PAIR(2, CreateAudioReverb), PAIR(3, CreateAudioVolumeMeter), PAIR(4, CreateFX),
    PAIR(5, X3DAudioCalculate), PAIR(6, X3DAudioInitialize), OPTIONAL_PAIR(7, XAudio2CreateWithVersionInfo),
#ifndef _WIN64
    { 8, "XAudio2Create@12", 1 }, { 9, "CreateAudioReverb@4", 1 },
    { 10, "CreateAudioVolumeMeter@4", 1 }, { 11, "XAudio2CreateWithVersionInfo@16", 1 },
#endif
};

static const Pair xaudio2_9_pairs[] = {
    PAIR(1, XAudio2Create), PAIR(2, CreateAudioReverb), PAIR(3, CreateAudioVolumeMeter), PAIR(4, CreateFX),
    PAIR(5, X3DAudioCalculate), PAIR(6, X3DAudioInitialize), OPTIONAL_PAIR(7, CreateAudioReverbV2_8),
    OPTIONAL_PAIR(8, XAudio2CreateV2_9), PAIR(9, XAudio2CreateWithVersionInfo),
    OPTIONAL_PAIR(10, XAudio2CreateWithSharedContexts),
};

static int check(const char *dll, const Pair *pairs, unsigned count) {
    HMODULE library = LoadLibraryA(dll);
    unsigned good = 0, absent = 0, bad = 0;
    if (!library) {
        printf("ORD FAIL %s load %lu\n", dll, GetLastError());
        return 1;
    }
    if (GetProcAddress(library, MAKEINTRESOURCEA(65535))) {
        printf("ORD FAIL %s unexpected #65535\n", dll);
        ++bad;
    }
    for (unsigned i = 0; i < count; ++i) {
        const Pair *p = &pairs[i];
        FARPROC by_name = GetProcAddress(library, p->name);
        FARPROC by_number = GetProcAddress(library, MAKEINTRESOURCEA(p->ordinal));
        if (by_name && by_name == by_number) ++good;
        else if (p->optional && !by_name && !by_number) ++absent;
        else {
            ++bad;
            printf("ORD FAIL %s #%u %s name=%d ordinal=%d\n", dll, (unsigned)p->ordinal,
                   p->name, by_name != NULL, by_number != NULL);
        }
    }
    printf("ORD %s equal=%u absent=%u failed=%u\n", dll, good, absent, bad);
    return bad != 0;
}

#define CHECK(dll) check(#dll ".dll", dll##_pairs, (unsigned)ARRAYSIZE(dll##_pairs))
int main(void) {
    int failed = 0;
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    failed |= CHECK(oleaut32);
    failed |= CHECK(shlwapi);
    failed |= CHECK(shell32);
    failed |= CHECK(d2d1);
    failed |= CHECK(xaudio2_8);
    failed |= CHECK(xaudio2_9);
    printf("ORD %u %s\n", (unsigned)(8 * sizeof(void *)), failed ? "FAIL" : "OK");
    return failed;
}

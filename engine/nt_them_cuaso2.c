// Bảng hàm của các tệp nt_them_cuaso2_*.c: cửa sổ, vỏ, COM, vòng sáu. Đứng sau mọi bảng chính, nên chỉ có hiệu lực với tên chưa ai viết.
#include "nt.h"

#define LIST(X) \
    X(dcomp, DCompositionCreateDevice) X(dcomp, DCompositionCreateDevice2) X(dcomp, DCompositionCreateDevice3) X(dcomp, DCompositionCreateSurfaceHandle) \
    X(dcomp, DCompositionAttachMouseWheelToHwnd) X(dcomp, DCompositionAttachMouseDragToHwnd) X(dcomp, DCompositionGetFrameId) X(dcomp, DCompositionBoostCompositorClock) \
    X(dcomp, DCompositionWaitForCompositorClock) X(dcomp, DllCanUnloadNow) X(dcomp, DllGetClassObject) X(riched20, CreateTextServices) X(riched20, ShutdownTextServices) \
    X(riched20, RichEditANSIWndProc) X(riched20, RichEdit10ANSIWndProc) X(riched20, REExtendedRegisterClass) X(msftedit, CreateTextServices) X(msftedit, ShutdownTextServices) \
    X(msftedit, RichEditANSIWndProc) X(msftedit, RichEdit10ANSIWndProc) X(msftedit, REExtendedRegisterClass) X(msftedit, DllGetVersion) X(riched32, DllGetVersion) \
    X(oleacc, CreateStdAccessibleObject) X(oleacc, CreateStdAccessibleProxyW) X(oleacc, AccessibleObjectFromWindow) X(oleacc, AccessibleObjectFromEvent) \
    X(oleacc, AccessibleObjectFromPoint) X(oleacc, AccessibleChildren) X(oleacc, WindowFromAccessibleObject) X(oleacc, LresultFromObject) X(oleacc, ObjectFromLresult) \
    X(oleacc, GetRoleTextA) X(oleacc, GetRoleTextW) X(oleacc, GetStateTextA) X(oleacc, GetStateTextW) X(oleacc, GetOleaccVersionInfo) X(uiautomationcore, UiaClientsAreListening) \
    X(uiautomationcore, UiaRaiseAutomationEvent) X(uiautomationcore, UiaRaiseAutomationPropertyChangedEvent) X(uiautomationcore, UiaRaiseStructureChangedEvent) \
    X(uiautomationcore, UiaRaiseAsyncContentLoadedEvent) X(uiautomationcore, UiaRaiseTextEditTextChangedEvent) X(uiautomationcore, UiaRaiseNotificationEvent) \
    X(uiautomationcore, UiaRaiseActiveTextPositionChangedEvent) X(uiautomationcore, UiaRaiseChangesEvent) X(uiautomationcore, UiaDisconnectProvider) \
    X(uiautomationcore, UiaDisconnectAllProviders) X(uiautomationcore, UiaReturnRawElementProvider) X(uiautomationcore, UiaHostProviderFromHwnd) \
    X(uiautomationcore, UiaGetReservedNotSupportedValue) X(uiautomationcore, UiaGetReservedMixedAttributeValue) X(uiautomationcore, UiaLookupId) \
    X(uiautomationcore, UiaHasServerSideProvider) X(uiautomationcore, UiaNodeFromHandle) X(uiautomationcore, DllGetClassObject) X(uiautomationcore, DllCanUnloadNow) \
    X(mscoree, CorBindToRuntime) X(mscoree, CorBindToRuntimeEx) X(mscoree, CorBindToCurrentRuntime) X(mscoree, CorBindToRuntimeHost) X(mscoree, CorBindToRuntimeByCfg) \
    X(mscoree, CLRCreateInstance) X(mscoree, ClrCreateManagedInstance) X(mscoree, CreateConfigStream) X(mscoree, GetCORVersion) X(mscoree, GetCORSystemDirectory) \
    X(mscoree, GetFileVersion) X(mscoree, GetRequestedRuntimeVersion) X(mscoree, GetRequestedRuntimeInfo) X(mscoree, GetRequestedRuntimeVersionForCLSID) \
    X(mscoree, GetVersionFromProcess) X(mscoree, GetRealProcAddress) X(mscoree, LoadLibraryShim) X(mscoree, LoadStringRC) X(mscoree, LoadStringRCEx) X(mscoree, LockClrVersion) \
    X(mscoree, CorExitProcess) X(mscoree, _CorExeMain) X(mscoree, _CorExeMain2) X(mscoree, _CorDllMain) X(mscoree, _CorValidateImage) X(mscoree, _CorImageUnloading) \
    X(mscoree, CoInitializeCor) X(mscoree, CoInitializeEE) X(mscoree, CoUninitializeEE) X(mscoree, CoUninitializeCor) X(mscoree, DllCanUnloadNow) X(mscoree, DllGetClassObject) \
    X(oledlg, OleUIInsertObjectA) X(oledlg, OleUIInsertObjectW) X(oledlg, OleUIPasteSpecialA) X(oledlg, OleUIPasteSpecialW) X(oledlg, OleUIEditLinksA) X(oledlg, OleUIEditLinksW) \
    X(oledlg, OleUIChangeIconA) X(oledlg, OleUIChangeIconW) X(oledlg, OleUIConvertA) X(oledlg, OleUIConvertW) X(oledlg, OleUIBusyA) X(oledlg, OleUIBusyW) \
    X(oledlg, OleUIChangeSourceA) X(oledlg, OleUIChangeSourceW) X(oledlg, OleUIObjectPropertiesA) X(oledlg, OleUIObjectPropertiesW) X(oledlg, OleUICanConvertOrActivateAs) \
    X(oledlg, OleUIUpdateLinksA) X(oledlg, OleUIUpdateLinksW) X(oledlg, OleUIAddVerbMenuA) X(oledlg, OleUIAddVerbMenuW) X(oledlg, OleUIPromptUserA) X(oledlg, OleUIPromptUserW) \
    X(hlink, HlinkNavigateString) X(hlink, HlinkSimpleNavigateToString) X(hlink, HlinkIsShortcut) X(hlink, HlinkCreateFromString) X(hlink, HlinkCreateFromMoniker) \
    X(hlink, HlinkCreateBrowseContext) X(hlink, HlinkQueryCreateFromData) X(hlink, DllCanUnloadNow) X(shdocvw, DllGetClassObject) X(shdocvw, DllCanUnloadNow) X(shdocvw, DllInstall) \
    X(shdocvw, DllRegisterServer) X(shdocvw, DllUnregisterServer) X(shdocvw, OpenURL) X(shdocvw, ImportPrivacySettings) X(ieframe, DllGetClassObject) X(ieframe, DllCanUnloadNow) \
    X(ieframe, IEIsProtectedModeProcess) X(ieframe, IEIsProtectedModeURL) X(ieframe, IELaunchURL) X(gamingtcui, ShowGameInviteUI) X(gamingtcui, ShowPlayerPickerUI) \
    X(gamingtcui, ShowProfileCardUI) X(gamingtcui, ShowChangeFriendRelationshipUI) X(gamingtcui, ShowTitleAchievementsUI) X(gamingtcui, CheckGamingPrivilegeWithUI) \
    X(gamingtcui, CheckGamingPrivilegeSilently) X(gamingtcui, ProcessPendingGameUI) X(gamingtcui, TryCancelPendingGameUI) X(shlwapi, SHRegOpenUSKeyA) X(shlwapi, SHRegOpenUSKeyW) \
    X(shlwapi, SHRegCreateUSKeyA) X(shlwapi, SHRegCreateUSKeyW) X(shlwapi, SHRegCloseUSKey) X(shlwapi, SHRegQueryUSValueA) X(shlwapi, SHRegQueryUSValueW) \
    X(shlwapi, SHRegWriteUSValueA) X(shlwapi, SHRegWriteUSValueW) X(shlwapi, SHRegSetUSValueA) X(shlwapi, SHRegSetUSValueW) X(shlwapi, SHRegDeleteUSValueA) \
    X(shlwapi, SHRegDeleteUSValueW) X(shlwapi, SHRegDeleteEmptyUSKeyA) X(shlwapi, SHRegDeleteEmptyUSKeyW) X(shlwapi, SHRegEnumUSKeyA) X(shlwapi, SHRegEnumUSKeyW) \
    X(shlwapi, SHRegEnumUSValueA) X(shlwapi, SHRegEnumUSValueW) X(shlwapi, SHRegQueryInfoUSKeyA) X(shlwapi, SHRegQueryInfoUSKeyW) X(shlwapi, SHDeleteOrphanKeyA) \
    X(shlwapi, SHDeleteOrphanKeyW) X(shlwapi, SHOpenRegStream2A) X(shlwapi, SHOpenRegStream2W) X(shlwapi, SHOpenRegStreamA) X(shlwapi, SHOpenRegStreamW) X(shlwapi, SHAllocShared) \
    X(shlwapi, SHLockShared) X(shlwapi, SHUnlockShared) X(shlwapi, SHFreeShared) X(shlwapi, StrRetToStrW) X(shlwapi, StrRetToStrA) X(shlwapi, StrRetToBufW) X(shlwapi, StrRetToBufA) \
    X(shlwapi, StrRetToBSTR) X(shlwapi, ShellMessageBoxW) X(shlwapi, ShellMessageBoxA) X(shlwapi, SHMessageBoxCheckW) X(shlwapi, SHMessageBoxCheckA) X(shlwapi, SHStripMneumonicW) \
    X(shlwapi, SHStripMneumonicA) X(shlwapi, SHUnicodeToAnsiCP) X(shlwapi, IntlStrEqWorkerW) X(shlwapi, IntlStrEqWorkerA) X(shlwapi, SHFormatDateTimeW) \
    X(shlwapi, SHFormatDateTimeA) X(shlwapi, PathCompactPathW) X(shlwapi, PathCompactPathA) X(shlwapi, PathSetDlgItemPathW) X(shlwapi, PathSetDlgItemPathA) X(shlwapi, AssocCreate) \
    X(shlwapi, AssocQueryKeyW) X(shlwapi, AssocQueryKeyA) X(shlwapi, AssocQueryStringByKeyW) X(shlwapi, AssocQueryStringByKeyA) X(shlwapi, AssocGetPerceivedType) \
    X(shlwapi, GetAcceptLanguagesW) X(shlwapi, GetAcceptLanguagesA) X(shlwapi, SHAutoComplete) X(shlwapi, SHSendMessageBroadcastW) X(shlwapi, SHSendMessageBroadcastA) \
    X(shlwapi, IUnknown_GetWindow) X(shlwapi, IUnknown_QueryStatus) X(shlwapi, IUnknown_Exec) X(shlwapi, SHIsChildOrSelf) X(shlwapi, GetMenuPosFromID) \
    X(shlwapi, IsInternetESCEnabled) X(shlwapi, WhichPlatform) X(shlwapi, MLLoadLibraryW) X(shlwapi, MLLoadLibraryA) X(shlwapi, MLFreeLibrary) X(shlwapi, SHPinDllOfCLSID) \
    X(shlwapi, SHGetInverseCMAP) X(shlwapi, SHCreateShellPalette) X(shlwapi, SHSkipJunction) X(shlwapi, SHRegisterValidateTemplate) X(shlwapi, SHGetViewStatePropertyBag) \
    X(shlwapi, SHCreateStreamWrapper) X(shlwapi, DelayLoadFailureHook) X(shlwapi, UrlFixupW) X(shlwapi, SHCreateThreadRef) X(shlwapi, SHReleaseThreadRef) \
    X(shlwapi, SHCreateWorkerWindowW) X(shlwapi, SHPackDispParamsV) X(shlwapi, ColorAdjustLuma) X(propsys, InitPropVariantFromBuffer) X(propsys, InitPropVariantFromStringVector) \
    X(propsys, InitPropVariantFromCLSID) X(propsys, InitPropVariantFromGUIDAsString) X(propsys, InitVariantFromGUIDAsString) X(propsys, InitVariantFromBuffer) \
    X(propsys, InitVariantFromFileTime) X(propsys, PropVariantToFileTime) X(propsys, PropVariantToBSTR) X(propsys, PropVariantToStringWithDefault) \
    X(propsys, VariantToStringWithDefault) X(propsys, VariantToString) X(propsys, PropVariantToBuffer) X(propsys, PropVariantToInt16) X(propsys, PropVariantToUInt16) \
    X(propsys, PropVariantToUInt32Vector) X(propsys, PropVariantGetStringElem) X(propsys, PropVariantToVariant) X(propsys, VariantToPropVariant) X(propsys, PropVariantChangeType) \
    X(propsys, PropVariantCompareEx) X(propsys, VariantCompare) X(propsys, VariantToGUID) X(propsys, PSCreatePropertyStoreFromObject) \
    X(propsys, PSGetPropertyDescriptionListFromString) X(propsys, PSGetPropertySystem) X(propsys, PSRefreshPropertySchema) X(propsys, PSRegisterPropertySchema) \
    X(propsys, PSUnregisterPropertySchema) X(propsys, DllCanUnloadNow) X(propsys, DllGetClassObject) X(propsys, DllRegisterServer) X(propsys, DllUnregisterServer) \
    X(ole32, PropVariantChangeType) X(ole32, CreateErrorInfo) X(ole32, SetErrorInfo) X(ole32, GetErrorInfo) X(ole32, PropSysAllocString) X(ole32, PropSysFreeString) \
    X(ole32, CoDosDateTimeToFileTime) X(ole32, CoFileTimeToDosDateTime) X(ole32, CoCreateInstanceFromApp) X(ole32, CoBuildVersion) X(ole32, OleBuildVersion) \
    X(ole32, CoGetCallerTID) X(ole32, CoGetCallState) X(ole32, CoGetActivationState) X(ole32, CoSetState) X(ole32, CoGetState) X(ole32, CoIsOle1Class) X(ole32, CoInitializeWOW) \
    X(ole32, OleInitializeWOW) X(ole32, CoRegisterActivationFilter) X(ole32, CoRegisterChannelHook) X(ole32, CoRegisterMallocSpy) X(ole32, CoRevokeMallocSpy) \
    X(ole32, CoRegisterSurrogateEx) X(ole32, CoGetInstanceFromIStorage) X(ole32, CoGetStandardMarshal) X(ole32, CoMarshalHresult) X(ole32, CoUnmarshalHresult) \
    X(ole32, RoGetAgileReference) X(ole32, IsValidInterface) X(ole32, DllDebugObjectRPCHook) X(ole32, Ole32DllGetClassObject) X(ole32, DestroyRunningObjectTable) \
    X(ole32, CreateILockBytesOnHGlobal) X(ole32, GetHGlobalFromILockBytes) X(ole32, StgIsStorageILockBytes) X(ole32, StgCreateDocfileOnILockBytes) \
    X(ole32, StgOpenStorageOnILockBytes) X(ole32, StgSetTimes) X(ole32, StgCreatePropStg) X(ole32, StgOpenPropStg) X(ole32, StgCreatePropSetStg) X(ole32, WriteClassStg) \
    X(ole32, ReadClassStg) X(ole32, GetClassFile) X(ole32, WriteFmtUserTypeStg) X(ole32, ReadFmtUserTypeStg) X(ole32, GetConvertStg) X(ole32, SetConvertStg) \
    X(ole32, FmtIdToPropStgName) X(ole32, PropStgNameToFmtId) X(ole32, OleSaveToStream) X(ole32, OleLoadFromStream) X(ole32, OleDraw) X(ole32, OleSave) X(ole32, OleLoad) \
    X(ole32, OleLockRunning) X(ole32, OleNoteObjectVisible) X(ole32, OleRegGetUserType) X(ole32, OleRegGetMiscStatus) X(ole32, OleRegEnumVerbs) X(ole32, OleRegEnumFormatEtc) \
    X(ole32, OleGetAutoConvert) X(ole32, OleSetAutoConvert) X(ole32, OleDoAutoConvert) X(ole32, OleGetIconOfClass) X(ole32, OleGetIconOfFile) \
    X(ole32, OleMetafilePictFromIconAndLabel) X(ole32, OleCreate) X(ole32, OleCreateDefaultHandler) X(ole32, OleCreateEmbeddingHelper) X(ole32, OleCreateFromFile) \
    X(ole32, OleCreateLinkToFile) X(ole32, OleCreateLink) X(ole32, OleCreateFromData) X(ole32, OleCreateLinkFromData) X(ole32, OleCreateStaticFromData) \
    X(ole32, OleQueryCreateFromData) X(ole32, OleQueryLinkFromData) X(ole32, CreateOleAdviseHolder) X(ole32, CreateDataAdviseHolder) X(ole32, CreateDataCache) \
    X(ole32, OleTranslateAccelerator) X(ole32, IsAccelerator) X(ole32, OleCreateMenuDescriptor) X(ole32, OleDestroyMenuDescriptor) X(ole32, OleSetMenuDescriptor) \
    X(ole32, OleConvertIStorageToOLESTREAM) X(ole32, OleConvertIStorageToOLESTREAMEx) X(ole32, OleConvertOLESTREAMToIStorage) X(ole32, BindMoniker) X(ole32, CreateAntiMoniker) \
    X(ole32, CreateClassMoniker) X(ole32, CreateGenericComposite) X(ole32, CreateObjrefMoniker) X(ole32, CreatePointerMoniker) X(ole32, MonikerCommonPrefixWith) \
    X(ole32, HWND_UserSize) X(ole32, HWND_UserMarshal) X(ole32, HWND_UserUnmarshal) X(ole32, HWND_UserFree) \
    X(ole32, HMENU_UserSize) X(ole32, HMENU_UserMarshal) X(ole32, HMENU_UserUnmarshal) X(ole32, HMENU_UserFree) X(ole32, HACCEL_UserSize) X(ole32, HACCEL_UserMarshal) \
    X(ole32, HACCEL_UserUnmarshal) X(ole32, HACCEL_UserFree) X(ole32, HICON_UserSize) X(ole32, HICON_UserMarshal) X(ole32, HICON_UserUnmarshal) X(ole32, HICON_UserFree) \
    X(ole32, HDC_UserSize) X(ole32, HDC_UserMarshal) X(ole32, HDC_UserUnmarshal) X(ole32, HDC_UserFree) X(ole32, HBITMAP_UserSize) X(ole32, HBITMAP_UserMarshal) \
    X(ole32, HBITMAP_UserUnmarshal) X(ole32, HBITMAP_UserFree) X(ole32, HBRUSH_UserSize) X(ole32, HBRUSH_UserMarshal) X(ole32, HBRUSH_UserUnmarshal) X(ole32, HBRUSH_UserFree) \
    X(ole32, HPALETTE_UserSize) X(ole32, HPALETTE_UserMarshal) X(ole32, HPALETTE_UserUnmarshal) X(ole32, HPALETTE_UserFree) X(ole32, StgCreateDocfile) X(ole32, StgOpenStorage) \
    X(ole32, StgCreateStorageEx) X(ole32, StgOpenStorageEx) X(oleaut32, VarDecFromUI1) X(oleaut32, VarDecFromI2) X(oleaut32, VarDecFromI4) X(oleaut32, VarDecFromI8) \
    X(oleaut32, VarDecFromR4) X(oleaut32, VarDecFromR8) X(oleaut32, VarDecFromDate) X(oleaut32, VarDecFromCy) X(oleaut32, VarDecFromBool) X(oleaut32, VarDecFromI1) \
    X(oleaut32, VarDecFromUI2) X(oleaut32, VarDecFromUI4) X(oleaut32, VarDecFromUI8) X(oleaut32, VarDecFromStr) X(oleaut32, VarI1FromDec) X(oleaut32, VarUI1FromDec) \
    X(oleaut32, VarI2FromDec) X(oleaut32, VarUI2FromDec) X(oleaut32, VarI4FromDec) X(oleaut32, VarUI4FromDec) X(oleaut32, VarI8FromDec) X(oleaut32, VarUI8FromDec) \
    X(oleaut32, VarR4FromDec) X(oleaut32, VarR8FromDec) X(oleaut32, VarDateFromDec) X(oleaut32, VarCyFromDec) X(oleaut32, VarBoolFromDec) X(oleaut32, VarBstrFromDec) \
    X(oleaut32, VarDecAdd) X(oleaut32, VarDecSub) X(oleaut32, VarDecMul) X(oleaut32, VarDecDiv) X(oleaut32, VarDecCmp) X(oleaut32, VarDecCmpR8) X(oleaut32, VarDecAbs) \
    X(oleaut32, VarDecNeg) X(oleaut32, VarDecFix) X(oleaut32, VarDecInt) X(oleaut32, VarDecRound) X(oleaut32, VarCyAdd) X(oleaut32, VarCySub) X(oleaut32, VarCyMul) \
    X(oleaut32, VarCyMulI4) X(oleaut32, VarCyMulI8) X(oleaut32, VarCyNeg) X(oleaut32, VarCyAbs) X(oleaut32, VarCyFix) X(oleaut32, VarCyInt) X(oleaut32, VarCyRound) \
    X(oleaut32, VarCyCmp) X(oleaut32, VarCyCmpR8) X(oleaut32, VarR4CmpR8) X(oleaut32, VarR8Pow) X(oleaut32, VarR8Round) X(oleaut32, VarI1FromDisp) X(oleaut32, VarUI1FromDisp) \
    X(oleaut32, VarI2FromDisp) X(oleaut32, VarUI2FromDisp) X(oleaut32, VarI4FromDisp) X(oleaut32, VarUI4FromDisp) X(oleaut32, VarI8FromDisp) X(oleaut32, VarUI8FromDisp) \
    X(oleaut32, VarR4FromDisp) X(oleaut32, VarR8FromDisp) X(oleaut32, VarDateFromDisp) X(oleaut32, VarCyFromDisp) X(oleaut32, VarBoolFromDisp) X(oleaut32, VarDecFromDisp) \
    X(oleaut32, VarBstrFromDisp) X(oleaut32, VarAdd) X(oleaut32, VarSub) X(oleaut32, VarMul) X(oleaut32, VarDiv) X(oleaut32, VarIdiv) X(oleaut32, VarMod) X(oleaut32, VarPow) \
    X(oleaut32, VarCat) X(oleaut32, VarAnd) X(oleaut32, VarOr) X(oleaut32, VarXor) X(oleaut32, VarEqv) X(oleaut32, VarImp) X(oleaut32, VarNeg) X(oleaut32, VarAbs) \
    X(oleaut32, VarFix) X(oleaut32, VarInt) X(oleaut32, VarRound) X(oleaut32, VarNot) X(oleaut32, VarParseNumFromStr) X(oleaut32, VarNumFromParseNum) X(oleaut32, VarFormatNumber) \
    X(oleaut32, VarFormatPercent) X(oleaut32, VarFormatCurrency) X(oleaut32, VarFormatDateTime) X(oleaut32, VarMonthName) X(oleaut32, VarWeekdayName) X(oleaut32, VarFormat) \
    X(oleaut32, VarTokenizeFormatString) X(oleaut32, VarFormatFromTokens) X(oleaut32, VarDateFromUdate) X(oleaut32, VarDateFromUdateEx) X(oleaut32, VarUdateFromDate) \
    X(oleaut32, GetAltMonthNames) X(oleaut32, VectorFromBstr) X(oleaut32, BstrFromVector) X(oleaut32, ClearCustData) X(oleaut32, SafeArrayGetRecordInfo) \
    X(oleaut32, SafeArraySetRecordInfo) X(oleaut32, GetRecordInfoFromGuids) X(oleaut32, GetRecordInfoFromTypeInfo) X(oleaut32, SetOaNoCache) X(oleaut32, UnRegisterTypeLibForUser) \
    X(oleaut32, CreateTypeLib) X(oleaut32, CreateTypeLib2) X(oleaut32, OleTranslateColor) X(oleaut32, OleIconToCursor) X(oleaut32, OleLoadPictureEx) X(oleaut32, OleLoadPictureFile) \
    X(oleaut32, OleSavePictureFile) X(oleaut32, OleCreatePropertyFrame) X(oleaut32, OleCreatePropertyFrameIndirect) X(oleaut32, DllCanUnloadNow) X(oleaut32, DllGetClassObject) \
    X(oleaut32, DllRegisterServer) X(oleaut32, DllUnregisterServer) X(oleaut32, BSTR_UserSize) X(oleaut32, BSTR_UserMarshal) X(oleaut32, BSTR_UserUnmarshal) \
    X(oleaut32, BSTR_UserFree) X(oleaut32, VARIANT_UserSize) X(oleaut32, VARIANT_UserMarshal) X(oleaut32, VARIANT_UserUnmarshal) X(oleaut32, VARIANT_UserFree) \
    X(oleaut32, LPSAFEARRAY_UserSize) X(oleaut32, LPSAFEARRAY_UserMarshal) X(oleaut32, LPSAFEARRAY_UserUnmarshal) X(oleaut32, LPSAFEARRAY_UserFree) X(shell32, SHGetDesktopFolder) \
    X(shell32, SHBindToObject) X(shell32, SHBindToParent) X(shell32, SHBindToFolderIDListParent) X(shell32, SHGetRealIDL) X(propsys, PSCreateMemoryPropertyStore) \
    X(shell32, SHGetPropertyStoreForWindow) X(shell32, SHGetPropertyStoreFromParsingName) X(shell32, SHPropStgCreate) X(shell32, SHPropStgReadMultiple) \
    X(shell32, SHPropStgWriteMultiple) X(shell32, SHCreateItemFromParsingName) X(shell32, SHCreateItemFromIDList) X(shell32, SHCreateShellItem) X(shell32, SHCreateItemWithParent) \
    X(shell32, SHCreateItemFromRelativeName) X(shell32, SHCreateItemInKnownFolder) X(shell32, SHGetKnownFolderItem) X(shell32, SHGetNameFromIDList) \
    X(shell32, SHGetIDListFromObject) X(shell32, SHGetItemFromObject) X(shell32, SHCreateShellItemArrayFromIDLists) X(shell32, SHCreateShellItemArray) \
    X(shell32, SHCreateShellItemArrayFromShellItem) X(shell32, SHCreateShellItemArrayFromDataObject) X(shell32, SHGetItemFromDataObject) X(shell32, ExtractIconExW) \
    X(shell32, ExtractIconExA) X(shell32, ExtractIconEx) X(shell32, ExtractIconW) X(shell32, ExtractIconA) X(shell32, ExtractAssociatedIconExW) X(shell32, ExtractAssociatedIconExA) \
    X(user32, PrivateExtractIconsW) X(user32, PrivateExtractIconsA) X(user32, PrivateExtractIconExW) X(user32, PrivateExtractIconExA) X(shell32, SHExtractIconsW) \
    X(shell32, PickIconDlg) X(shell32, FreeIconList) X(shell32, ILCreateFromPath) X(shell32, SHCloneSpecialIDList) X(shell32, ILSaveToStream) X(shell32, ILLoadFromStream) \
    X(shell32, SHFileOperation) X(shell32, SHGetFileInfo) X(shell32, SHBrowseForFolder) X(shell32, SHGetPathFromIDList) X(shell32, Shell_NotifyIcon) X(shell32, ShellExecuteEx) \
    X(shell32, SHGetNewLinkInfo) X(shell32, SHGetDiskFreeSpaceA) X(shell32, StrChrIA) X(shell32, StrChrIW) X(shell32, StrNCmpA) X(shell32, StrNCmpW) X(shell32, StrNCmpIA) \
    X(shell32, StrNCmpIW) X(shell32, StrCpyNA) X(shell32, StrCpyNW) X(shell32, StrNCpyA) X(shell32, StrNCpyW) X(shell32, StrRChrA) X(shell32, StrRChrIA) X(shell32, StrRChrIW) \
    X(shell32, StrRStrIA) X(shell32, StrRStrIW) X(shell32, SHCLSIDFromString) X(shell32, SHAllocShared) X(shell32, SHLockShared) X(shell32, SHUnlockShared) X(shell32, SHFreeShared) \
    X(shell32, SHILCreateFromPath) X(shell32, DriveType) X(shell32, IsLFNDriveA) X(shell32, IsLFNDriveW) X(shell32, IsLFNDrive) X(shell32, Win32DeleteFile) \
    X(shell32, PathYetAnotherMakeUniqueName) X(shell32, PathMakeUniqueName) X(shell32, PathGetShortPath) X(shell32, PathQualify) X(shell32, PathResolve) \
    X(shell32, PathProcessCommand) X(shell32, CheckEscapesA) X(shell32, CheckEscapesW) X(shell32, SHPathPrepareForWriteW) X(shell32, SHPathPrepareForWriteA) \
    X(shell32, SHOpenWithDialog) X(shell32, SHAssocEnumHandlersForProtocolByApplication) X(shell32, SHAssocEnumHandlers) X(shell32, SHEvaluateSystemCommandTemplate) \
    X(shell32, SHGetLocalizedName) X(shell32, SHRemoveLocalizedName) X(shell32, SHIsFileAvailableOffline) X(shell32, SHSetTemporaryPropertyForItem) X(shell32, SHFlushClipboard) \
    X(shell32, SHLoadInProc) X(shell32, SHLoadNonloadedIconOverlayIdentifiers) X(shell32, SHGetIconOverlayIndexA) X(shell32, SHGetIconOverlayIndexW) \
    X(shell32, SHEnumerateUnreadMailAccountsW) X(shell32, SHSetUnreadMailCountW) X(shell32, SHMultiFileProperties) X(shell32, SHObjectProperties) X(shell32, SHFormatDrive) \
    X(shell32, SHFindFiles) X(shell32, SHCreateQueryCancelAutoPlayMoniker) X(shell32, SHCreateAssociationRegistration) X(shell32, SHCreateDefaultContextMenu) \
    X(shell32, SHCreateShellFolderView) X(shell32, SHCreateShellFolderViewEx) X(shell32, CDefFolderMenu_Create2) X(shell32, SHCreateFileExtractIconW) \
    X(shell32, SHShellFolderView_Message) X(shell32, SHGetInstanceExplorer) X(shell32, SHSetInstanceExplorer) X(shell32, SHGetSetFolderCustomSettings) \
    X(shell32, SHMapPIDLToSystemImageListIndex) X(shell32, SHMapIDListToImageListIndexAsync) X(shell32, SHUpdateImageW) X(shell32, SHUpdateImageA) \
    X(shell32, SHUpdateRecycleBinIcon) X(shell32, SHHandleUpdateImage) X(shell32, SHChangeNotification_Lock) X(shell32, SHChangeNotification_Unlock) X(shell32, SHLimitInputEdit) \
    X(shell32, SHRunControlPanel) X(shell32, Control_RunDLLW) X(shell32, Control_RunDLLA) X(shell32, Control_RunDLL) X(shell32, ShellExec_RunDLLW) X(shell32, ShellExec_RunDLLA) \
    X(shell32, ShellExec_RunDLL) X(shell32, OpenAs_RunDLLW) X(shell32, OpenAs_RunDLLA) X(shell32, OpenAs_RunDLL) X(shell32, RegenerateUserEnvironment) X(shell32, RestartDialog) \
    X(shell32, RestartDialogEx) X(shell32, ReadCabinetState) X(shell32, WriteCabinetState) X(shell32, OpenRegStream) X(shell32, SheGetDirA) X(shell32, SheGetDirW) \
    X(shell32, SheChangeDirA) X(shell32, SheChangeDirW) X(shell32, SHGetNewLinkInfoW) X(shell32, SHGetNewLinkInfoA) X(shell32, SHGetDataFromIDListW) \
    X(shell32, SHGetDataFromIDListA) X(shell32, DAD_SetDragImage) X(shell32, DAD_ShowDragImage) X(shell32, DAD_DragEnterEx) X(shell32, DAD_DragMove) X(shell32, DAD_DragLeave) \
    X(shell32, DAD_AutoScroll) X(shell32, SHDoDragDrop) X(shell32, Shell_GetImageLists) X(shell32, Shell_GetCachedImageIndexW) X(shell32, Shell_GetCachedImageIndexA) \
    X(shell32, Shell_GetCachedImageIndex) X(shell32, Shell_MergeMenus) X(shell32, SignalFileOpen) X(shell32, ShellHookProc) X(shell32, SHFlushSFCache) \
    X(shell32, SHFind_InitMenuPopup) X(shell32, SHAddFromPropSheetExtArray) X(shell32, SHReplaceFromPropSheetExtArray) X(shell32, SHCreatePropSheetExtArray) \
    X(shell32, SHDestroyPropSheetExtArray) X(shell32, GetFileNameFromBrowse) X(shell32, InitNetworkAddressControl) X(shell32, ExtractVersionResource16W) X(shell32, CallCPLEntry16) \
    X(shell32, WOWShellExecute) X(shell32, ShellMessageBoxW) X(shell32, ShellMessageBoxA) X(shell32, SHCreateStdEnumFmtEtc) X(shell32, SHCreateDataObject) \
    X(shell32, CIDLData_CreateFromIDArray) X(shell32, SHHelpShortcuts_RunDLLW) X(shell32, SHHelpShortcuts_RunDLLA) X(shell32, SHHelpShortcuts_RunDLL) \
    X(shell32, Control_FillCache_RunDLLW) X(shell32, Control_FillCache_RunDLLA) X(shell32, Control_FillCache_RunDLL) X(shell32, ILLoadFromStreamEx) X(user32, DdeInitializeA) \
    X(user32, DdeInitializeW) X(user32, DdeGetLastError) X(user32, DdeCreateStringHandleW) X(user32, DdeCreateStringHandleA) X(user32, DdeFreeStringHandle) \
    X(user32, DdeKeepStringHandle) X(user32, DdeCmpStringHandles) X(user32, DdeQueryStringW) X(user32, DdeQueryStringA) X(user32, DdeNameService) X(user32, DdeConnect) \
    X(user32, DdeReconnect) X(user32, DdeDisconnect) X(user32, DdeConnectList) X(user32, DdeDisconnectList) X(user32, DdeQueryNextServer) X(user32, DdeSetUserHandle) \
    X(user32, DdeQueryConvInfo) X(user32, DdeCreateDataHandle) X(user32, DdeAddData) X(user32, DdeGetData) X(user32, DdeAccessData) X(user32, DdeUnaccessData) \
    X(user32, DdeFreeDataHandle) X(user32, DdeClientTransaction) X(user32, DdePostAdvise) X(user32, DdeAbandonTransaction) X(user32, DdeEnableCallback) \
    X(user32, DdeImpersonateClient) X(user32, DdeSetQualityOfService) X(user32, ImpersonateDdeClientWindow) X(user32, DdeUninitialize) X(user32, PackDDElParam) \
    X(user32, UnpackDDElParam) X(user32, FreeDDElParam) X(user32, ReuseDDElParam) X(user32, EnumPropsA) X(user32, EnumPropsW) X(user32, EnumPropsExA) X(user32, EnumPropsExW) \
    X(user32, TileWindows) X(user32, TileChildWindows) X(user32, CascadeWindows) X(user32, CascadeChildWindows) X(user32, ArrangeIconicWindows) X(user32, AnyPopup) \
    X(user32, CreateMDIWindowW) X(user32, CreateMDIWindowA) X(user32, RealGetWindowClassA) X(user32, RealGetWindowClassW) X(user32, RealGetWindowClass) \
    X(user32, GetWindowModuleFileName) X(user32, TranslateAccelerator) X(user32, GetAltTabInfoA) X(user32, GetAltTabInfo) X(user32, EditWndProc) X(user32, EnumDesktopsA) \
    X(user32, EnumWindowStationsA) X(user32, CreateWindowStationA) X(user32, SetWindowWord) X(user32, SetClassWord) X(user32, SetLastErrorEx) X(user32, SetDebugErrorLevel) \
    X(user32, GetInternalWindowPos) X(user32, SetInternalWindowPos) X(user32, ScrollChildren) X(user32, CalcMenuBar) X(user32, DrawMenuBarTemp) X(user32, InternalGetWindowIcon) \
    X(user32, IsWindowRedirectedForPrint) X(user32, IsWinEventHookInstalled) X(user32, GetProgmanWindow) X(user32, SetProgmanWindow) X(user32, GetTaskmanWindow) \
    X(user32, SetTaskmanWindow) X(user32, SetShellWindowEx) X(user32, SetSystemTimer) X(user32, KillSystemTimer) X(user32, SetSystemMenu) X(user32, SetSysColorsTemp) \
    X(user32, SetDeskWallpaper) X(user32, PaintDesktop) X(user32, DrawAnimatedRects) X(user32, DrawCaptionTempW) X(user32, DrawCaptionTempA) X(user32, DrawStateA) \
    X(user32, GrayStringW) X(user32, GrayStringA) X(user32, DragObject) X(user32, AlignRects) X(user32, ChangeMenuW) X(user32, ChangeMenuA) X(user32, CopyAcceleratorTableW) \
    X(user32, CopyAcceleratorTableA) X(user32, CharToOemBuffW) X(user32, OemToCharBuffA) X(user32, OemToCharBuffW) X(user32, OemKeyScan) X(user32, LoadCursorFromFileW) \
    X(user32, LoadKeyboardLayoutEx) X(user32, LoadLocalFonts) X(user32, LockWorkStation) X(user32, GetCursorFrameInfo) X(user32, DlgDirListComboBoxW) X(user32, DlgDirListComboBoxA) \
    X(user32, DlgDirSelectComboBoxExW) X(user32, DlgDirSelectComboBoxExA) X(user32, DlgDirSelectExW) X(user32, DlgDirSelectExA) X(user32, CreateDialogIndirectParamAorW) \
    X(user32, DialogBoxIndirectParamAorW) X(user32, GetPointerFrameInfoHistory) X(user32, GetPointerFramePenInfo) X(user32, GetPointerFramePenInfoHistory) \
    X(user32, GetPointerFrameTouchInfo) X(user32, GetPointerFrameTouchInfoHistory) X(user32, GetPointerPenInfoHistory) X(user32, GetPointerTouchInfoHistory) \
    X(user32, GetPointerDeviceProperties) X(user32, GetPointerDeviceRects) X(user32, GetRawPointerDeviceData) X(user32, RegisterTouchHitTestingWindow) \
    X(user32, EvaluateProximityToRect) X(user32, PackTouchHitTestingProximityEvaluation) X(user32, GetGestureConfig) X(user32, GetGestureExtraArgs) \
    X(user32, GetDpiForMonitorInternal) X(user32, GetProcessDpiAwarenessInternal) X(user32, SetProcessDpiAwarenessInternal) X(user32, LogicalToPhysicalPointForPerMonitorDPI) \
    X(user32, PhysicalToLogicalPointForPerMonitorDPI) X(user32, DisplayConfigSetDeviceInfo) X(user32, GetUpdatedClipboardFormats) X(user32, UpdateLayeredWindowIndirect) \
    X(user32, SetUserObjectInformationW) X(user32, SetUserObjectInformationA) X(user32, SetWindowStationUser) X(user32, UserHandleGrantAccess) X(user32, UserRealizePalette) \
    X(user32, GetAppCompatFlags) X(user32, GetAppCompatFlags2) X(user32, BroadcastSystemMessage) X(user32, BroadcastSystemMessageExW) X(user32, BroadcastSystemMessageExA) \
    X(user32, WinHelpW) X(user32, WinHelpA) X(user32, SendIMEMessageExW) X(user32, SendIMEMessageExA) X(user32, WINNLSEnableIME) X(user32, WINNLSGetEnableStatus) \
    X(user32, WINNLSGetIMEHotkey) X(user32, RegisterLogonProcess) X(user32, RegisterServicesProcess) X(user32, RegisterSystemThread) X(user32, RegisterTasklist) \
    X(user32, SetLogonNotifyWindow) X(user32, RegisterUserApiHook) X(user32, UnregisterUserApiHook) X(user32, UserRegisterWowHandlers) X(user32, User32InitializeImmEntryTable) \
    X(user32, UserClientDllInitialize) X(gdi32, CopyEnhMetaFileW) X(gdi32, CopyEnhMetaFileA) X(gdi32, CopyMetaFileW) X(gdi32, CopyMetaFileA) X(gdi32, GetEnhMetaFileDescriptionW) \
    X(gdi32, GetEnhMetaFileDescriptionA) X(gdi32, GetEnhMetaFilePaletteEntries) X(gdi32, GetEnhMetaFilePixelFormat) X(gdi32, SetROP2) X(gdi32, GetROP2) X(gdi32, GetColorAdjustment) \
    X(gdi32, SetColorAdjustment) X(gdi32, CreateColorSpaceA) X(gdi32, CreateColorSpaceW) X(gdi32, DeleteColorSpace) X(gdi32, SetColorSpace) X(gdi32, GetColorSpace) \
    X(gdi32, GetLogColorSpaceA) X(gdi32, GetLogColorSpaceW) X(gdi32, SetICMProfileA) X(gdi32, SetICMProfileW) X(gdi32, EnumICMProfilesA) X(gdi32, EnumICMProfilesW) \
    X(gdi32, UpdateICMRegKeyA) X(gdi32, UpdateICMRegKeyW) X(gdi32, CreateDIBPatternBrush) X(gdi32, CreateDiscardableBitmap) X(gdi32, FixBrushOrgEx) X(gdi32, GetGlyphOutline) \
    X(gdi32, GetKerningPairs) X(gdi32, GetTextExtentExPointI) X(gdi32, GdiSwapBuffers) X(gdi32, GdiSetPixelFormat) X(gdi32, GdiDescribePixelFormat) X(gdi32, GdiComment) \
    X(gdi32, SetAbortProc) X(gdi32, DrawEscape) X(gdi32, NamedEscape) X(gdi32, EnableEUDC) X(gdi32, FontIsLinked) X(gdi32, GdiGetCodePage) X(gdi32, GdiGetCharDimensions) \
    X(gdi32, GetCharWidthInfo) X(gdi32, GdiRealizationInfo) X(gdi32, GetFontRealizationInfo) X(gdi32, GetFontFileInfo) X(gdi32, GetFontFileData) X(gdi32, GetFontResourceInfoW) \
    X(gdi32, GdiGetDevmodeForPage) X(gdi32, GdiConvertToDevmodeW) X(gdi32, GdiGetSpoolFileHandle) X(gdi32, GdiDeleteSpoolFileHandle) X(gdi32, GdiGetSpoolMessage) \
    X(gdi32, GdiInitSpool) X(gdi32, GdiInitializeLanguagePack) X(gdi32, GdiDllInitialize) X(gdi32, GdiEntry13) X(gdi32, GdiDrawStream) X(gdi32, GdiIsMetaPrintDC) \
    X(gdi32, GdiIsPlayMetafileDC) X(gdi32, GdiIsMetaFileDC) X(gdi32, SetMagicColors) X(gdi32, SetVirtualResolution) X(gdi32, SetBoundsRect) X(gdi32, GetBoundsRect) \
    X(gdi32, SetMetaRgn) X(gdi32, GetMetaRgn) X(gdi32, MirrorRgn) X(gdi32, GetRelAbs) X(gdi32, SetRelAbs) X(gdi32, GetTransform) X(gdi32, PlayMetaFileRecord) \
    X(gdi32, PlayEnhMetaFileRecord) X(gdi32, EnumMetaFile) X(gdi32, GetWinMetaFileBits) X(gdi32, SetWinMetaFileBits) X(gdi32, D3DKMTEnumAdapters) X(gdi32, D3DKMTCheckOcclusion) \
    X(gdi32, D3DKMTCheckVidPnExclusiveOwnership) X(gdi32, D3DKMTSetVidPnSourceOwner) X(gdi32, D3DKMTSetQueuedLimit) X(gdi32, D3DKMTOpenAdapterFromDeviceName) \
    X(gdi32, D3DKMTOpenNtHandleFromName) X(gdi32, D3DKMTOpenSyncObjectNtHandleFromName) X(gdi32, D3DKMTCreateAllocation2) X(gdi32, D3DKMTDestroyAllocation2) \
    X(gdi32, D3DKMTCreateKeyedMutex) X(gdi32, D3DKMTCreateKeyedMutex2) X(gdi32, D3DKMTOpenKeyedMutex) X(gdi32, D3DKMTOpenKeyedMutex2) X(gdi32, D3DKMTOpenKeyedMutexFromNtHandle) \
    X(gdi32, D3DKMTAcquireKeyedMutex) X(gdi32, D3DKMTAcquireKeyedMutex2) X(gdi32, D3DKMTReleaseKeyedMutex) X(gdi32, D3DKMTReleaseKeyedMutex2) \
    X(gdi32, D3DKMTCreateSynchronizationObject) X(gdi32, D3DKMTCreateSynchronizationObject2) X(gdi32, D3DKMTOpenSynchronizationObject) X(gdi32, D3DKMTOpenSyncObjectFromNtHandle2) \
    X(gdi32, D3DKMTSignalSynchronizationObjectFromCpu) X(gdi32, D3DKMTWaitForSynchronizationObjectFromCpu) X(comctl32, DPA_Create) X(comctl32, DPA_CreateEx) \
    X(comctl32, DPA_Destroy) X(comctl32, DPA_Grow) X(comctl32, DPA_GetPtr) X(comctl32, DPA_GetPtrIndex) X(comctl32, DPA_InsertPtr) X(comctl32, DPA_SetPtr) \
    X(comctl32, DPA_DeletePtr) X(comctl32, DPA_DeleteAllPtrs) X(comctl32, DPA_EnumCallback) X(comctl32, DPA_DestroyCallback) X(comctl32, DPA_Clone) X(comctl32, DPA_Sort) \
    X(comctl32, DPA_Search) X(comctl32, DPA_Merge) X(comctl32, DPA_LoadStream) X(comctl32, DPA_SaveStream) X(comctl32, DSA_Create) X(comctl32, DSA_Destroy) \
    X(comctl32, DSA_GetItemPtr) X(comctl32, DSA_GetItem) X(comctl32, DSA_SetItem) X(comctl32, DSA_InsertItem) X(comctl32, DSA_DeleteItem) X(comctl32, DSA_DeleteAllItems) \
    X(comctl32, DSA_EnumCallback) X(comctl32, DSA_DestroyCallback) X(comctl32, Str_SetPtrW) X(comctl32, InitializeFlatSB) X(comctl32, UninitializeFlatSB) \
    X(comctl32, FlatSB_EnableScrollBar) X(comctl32, FlatSB_GetScrollInfo) X(comctl32, FlatSB_GetScrollPos) X(comctl32, FlatSB_GetScrollRange) X(comctl32, FlatSB_SetScrollInfo) \
    X(comctl32, FlatSB_SetScrollPos) X(comctl32, FlatSB_SetScrollRange) X(comctl32, FlatSB_ShowScrollBar) X(comctl32, FlatSB_GetScrollProp) X(comctl32, FlatSB_SetScrollProp) \
    X(comctl32, DrawStatusText) X(comctl32, PropertySheet) X(comctl32, CreatePropertySheetPage) X(comctl32, ImageList_LoadImage) X(comctl32, DestroyPropertySheetPage) \
    X(comctl32, DllGetVersion) X(comctl32, GetMUILanguage) X(comctl32, InitMUILanguage) X(comctl32, RegisterClassNameW) X(comctl32, GetEffectiveClientRect) \
    X(comctl32, ShowHideMenuCtl) X(comctl32, MenuHelp) X(comctl32, MakeDragList) X(comctl32, LBItemFromPt) X(comctl32, DrawInsert) X(comctl32, CreateMRUListW) \
    X(comctl32, AddMRUStringW) X(comctl32, EnumMRUListW) X(comctl32, FreeMRUList) X(comctl32, ImageList_BeginDrag) X(comctl32, ImageList_EndDrag) X(comctl32, ImageList_DragEnter) \
    X(comctl32, ImageList_DragMove) X(comctl32, ImageList_DragLeave) X(comctl32, ImageList_DragShowNolock) X(comctl32, ImageList_GetDragImage) \
    X(comctl32, ImageList_SetDragCursorImage) X(comctl32, ImageList_AddIcon) X(comctl32, ImageList_GetImageRect) X(comctl32, ImageList_SetOverlayImage) \
    X(comctl32, ImageList_SetFilter) X(comctl32, ImageList_GetFlags) X(comctl32, ImageList_SetFlags) X(comctl32, ImageList_Copy) X(comctl32, ImageList_Merge) \
    X(comctl32, ImageList_Read) X(comctl32, ImageList_Write) X(comctl32, HIMAGELIST_QueryInterface) X(comctl32, CreateMappedBitmap) X(comctl32, CreateToolbar) \
    X(uxtheme, GetThemeBool) X(uxtheme, GetThemeEnumValue) X(uxtheme, GetThemeFilename) X(uxtheme, GetThemeIntList) X(uxtheme, GetThemePosition) X(uxtheme, GetThemePropertyOrigin) \
    X(uxtheme, GetThemeRect) X(uxtheme, GetThemeStream) X(uxtheme, GetThemeString) X(uxtheme, GetThemeBitmap) X(uxtheme, GetThemeTextMetrics) X(uxtheme, GetThemeBackgroundRegion) \
    X(uxtheme, HitTestThemeBackground) X(uxtheme, DrawThemeIcon) X(uxtheme, GetThemeDocumentationProperty) X(uxtheme, GetThemeSysBool) X(uxtheme, GetThemeSysColorBrush) \
    X(uxtheme, GetThemeSysInt) X(uxtheme, GetThemeSysString) X(uxtheme, IsThemeDialogTextureEnabled) X(uxtheme, GetBufferedPaintBits) X(uxtheme, GetBufferedPaintDC) \
    X(uxtheme, GetBufferedPaintTargetDC) X(uxtheme, GetBufferedPaintTargetRect) X(uxtheme, BufferedPaintClear) X(uxtheme, BufferedPaintRenderAnimation) \
    X(uxtheme, BeginBufferedAnimation) X(uxtheme, EndBufferedAnimation) X(uxtheme, GetImmersiveUserColorSetPreference) X(uxtheme, GetImmersiveColorFromColorSetEx) \
    X(dwmapi, DwmAttachMilContent) X(dwmapi, DwmDetachMilContent) X(dwmapi, DwmGetGraphicsStreamClient) X(dwmapi, DwmGetGraphicsStreamTransformHint) \
    X(dwmapi, DwmGetTransportAttributes) X(dwmapi, DwmSetPresentParameters) X(dwmapi, DwmShowContact) X(dwmapi, DwmModifyPreviousDxFrameDuration) X(dwmapi, DwmSetDxFrameDuration) X(uxtheme, BeginPanningFeedback) X(uxtheme, UpdatePanningFeedback) X(uxtheme, EndPanningFeedback) X(msimg32, DllInitialize) X(msimg32, vSetDdrawflag) X(imm32, ImmCreateIMCC) \
    X(imm32, ImmDestroyIMCC) X(imm32, ImmReSizeIMCC) X(imm32, ImmGetIMCCSize) X(imm32, ImmGetIMCCLockCount) X(imm32, ImmGetIMCLockCount) X(imm32, ImmDisableIme) \
    X(imm32, ImmDisableLegacyIME) X(imm32, ImmEnumInputContext) X(imm32, ImmActivateLayout) X(imm32, ImmFreeLayout) X(imm32, ImmLoadIME) X(imm32, ImmConfigureIMEW) \
    X(imm32, ImmConfigureIMEA) X(imm32, ImmInstallIMEW) X(imm32, ImmInstallIMEA) X(imm32, ImmEnumRegisterWordW) X(imm32, ImmEnumRegisterWordA) X(imm32, ImmRegisterWordW) \
    X(imm32, ImmRegisterWordA) X(imm32, ImmUnregisterWordW) X(imm32, ImmUnregisterWordA) X(imm32, ImmGetRegisterWordStyleW) X(imm32, ImmGetRegisterWordStyleA) \
    X(imm32, ImmGetConversionListW) X(imm32, ImmGetConversionListA) X(imm32, ImmGetCandidateListCountA) X(imm32, ImmGetGuideLineA) X(imm32, ImmGetImeMenuItemsW) \
    X(imm32, ImmGetImeMenuItemsA) X(imm32, ImmGetHotKey) X(imm32, ImmGenerateMessage) X(imm32, ImmProcessKey) X(imm32, ImmTranslateMessage) X(imm32, ImmSetActiveContext) \
    X(imm32, ImmRequestMessageW) X(imm32, ImmRequestMessageA) X(imm32, ImmCreateSoftKeyboard) X(imm32, ImmDestroySoftKeyboard) X(imm32, ImmShowSoftKeyboard) \
    X(imm32, ImmSetStatusWindowPos) X(imm32, ImmGetStatusWindowPos) X(imm32, ImmGetCompositionFontW) X(imm32, ImmGetCompositionFontA) X(imm32, CtfImmIsCiceroEnabled) \
    X(imm32, CtfImmHideToolbarWnd) X(imm32, CtfImmRestoreToolbarWnd) X(usp10, ScriptGetFontScriptTags) X(usp10, ScriptGetFontLanguageTags) X(usp10, ScriptGetFontFeatureTags) \
    X(usp10, ScriptGetFontAlternateGlyphs) X(usp10, ScriptItemizeOpenType) X(usp10, ScriptJustify) X(usp10, ScriptApplyLogicalWidth) X(usp10, ScriptShapeOpenType) \
    X(usp10, ScriptPlaceOpenType) X(gdi32, ScriptApplyLogicalWidth) X(gdi32, ScriptGetFontAlternateGlyphs) X(gdi32, ScriptGetFontFeatureTags) X(gdi32, ScriptGetFontLanguageTags) \
    X(gdi32, ScriptGetFontScriptTags) X(gdi32, ScriptItemizeOpenType) X(gdi32, ScriptJustify) X(gdi32, ScriptShapeOpenType) X(gdi32, ScriptPlaceOpenType)
#define DECL(dll, name) u64 c2_##dll##_##name(Cpu *);
LIST(DECL)
#define ROW(dll, name) { #dll, #name, c2_##dll##_##name, NULL },
extern const Api api_cuaso2[];
const Api api_cuaso2[] = { LIST(ROW) { 0 } };

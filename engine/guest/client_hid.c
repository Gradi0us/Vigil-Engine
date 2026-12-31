// Run on the engine with VIGIL_HID_REPORTS=1, no physical input required.
// Imports from the normal hid.dll import library, no local driver binary.
#define _WIN32_WINNT 0x0602
#include <windows.h>
#include <hidsdi.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { printf("ERR line=%d\n", __LINE__); return 1; } passed++; } while (0)
static int passed;
int main(void) {
    RAWINPUTDEVICELIST devices[8];
    UINT n = 0;
    CHECK(GetRawInputDeviceList(NULL, &n, sizeof(*devices)) == 0 && n == 2);
    CHECK(GetRawInputDeviceList(devices, &n, sizeof(*devices)) == 2);
    int found = 0;
    for (UINT i = 0; i < n; i++) {
        HANDLE h = devices[i].hDevice;
        BYTE storage[512] = {0};
        UINT bytes = 0;
        CHECK(GetRawInputDeviceInfoW(h, RIDI_PREPARSEDDATA, NULL, &bytes) == 0);
        if (!bytes) continue;
        CHECK(bytes <= sizeof(storage));
        CHECK(GetRawInputDeviceInfoW(h, RIDI_PREPARSEDDATA, storage, &bytes) == bytes);
        PHIDP_PREPARSED_DATA ppd = (PHIDP_PREPARSED_DATA)storage;
        HIDP_CAPS caps;
        CHECK(HidP_GetCaps(ppd, &caps) == HIDP_STATUS_SUCCESS);
        HIDP_LINK_COLLECTION_NODE node = {0};
        ULONG nc = 1;
        CHECK(HidP_GetLinkCollectionNodes(&node, &nc, ppd) == HIDP_STATUS_SUCCESS && nc == 1);
        CHECK(node.LinkUsage == caps.Usage && node.LinkUsagePage == caps.UsagePage);
        CHECK(node.CollectionType == 1);
        char r[10];
        memset(r, 0x55, sizeof(r));
        ULONG size = caps.InputReportByteLength;
        CHECK(size < sizeof(r));
        CHECK(HidP_InitializeReportForID(HidP_Input, 0, ppd, r, size - 1) == HIDP_STATUS_INVALID_REPORT_LENGTH);
        CHECK(HidP_InitializeReportForID(HidP_Input, 0, ppd, r, size) == HIDP_STATUS_SUCCESS);
        CHECK(r[size] == 0x55 && !r[0]);
        HIDP_BUTTON_CAPS buttons[3];
        USHORT count = 3;
        CHECK(HidP_GetButtonCaps(HidP_Input, buttons, &count, ppd) == HIDP_STATUS_SUCCESS);
        CHECK(count == caps.NumberInputButtonCaps);
        HIDP_DATA data[16];
        ULONG dc = 16, len = 16;
        USAGE usages[16];
        USAGE_AND_PAGE pairs[16];
        if (devices[i].dwType == RIM_TYPEMOUSE) {
            CHECK(buttons[0].UsagePage == 9 && buttons[0].Range.UsageMax == 5);
            CHECK(HidP_MaxDataListLength(HidP_Input, ppd) == 8);
            HIDP_VALUE_CAPS val[3];
            count = 1;
            CHECK(HidP_GetValueCaps(HidP_Input, val, &count, ppd) == HIDP_STATUS_BUFFER_TOO_SMALL && count == 3);
            CHECK(HidP_GetValueCaps(HidP_Input, val, &count, ppd) == HIDP_STATUS_SUCCESS);
            CHECK(val[0].NotRange.Usage == 0x30 && val[2].NotRange.DataIndex == 7);
            CHECK(val[1].BitSize == 8 && val[1].ReportCount == 1 && !val[1].IsAbsolute);
            count = 1;
            CHECK(HidP_GetSpecificValueCaps(HidP_Input, 1, 0, 0x31, val, &count, ppd) == HIDP_STATUS_SUCCESS);
            CHECK(count == 1 && val[0].NotRange.DataIndex == 6);
            CHECK(HidP_SetUsageValue(HidP_Input, 1, 0, 0x30, 127, ppd, r, size) == HIDP_STATUS_SUCCESS);
            CHECK(HidP_SetScaledUsageValue(HidP_Input, 1, 0, 0x31, -17, ppd, r, size) == HIDP_STATUS_SUCCESS);
            CHECK(HidP_SetScaledUsageValue(HidP_Input, 1, 0, 0x31, 128, ppd, r, size) == HIDP_STATUS_VALUE_OUT_OF_RANGE);
            char a[] = {3, 4};
            CHECK(HidP_SetUsageValueArray(HidP_Input, 1, 0, 0x31, a, 2, ppd, r, size) == HIDP_STATUS_NOT_VALUE_ARRAY);
            LONG scaled = 0;
            ULONG raw = 0;
            CHECK(HidP_GetScaledUsageValue(HidP_Input, 1, 0, 0x31, &scaled, ppd, r, size) == HIDP_STATUS_SUCCESS && scaled == -17);
            CHECK(HidP_GetUsageValue(HidP_Input, 1, 0, 0x31, &raw, ppd, r, size) == HIDP_STATUS_SUCCESS && raw == 239);
            r[1] = 17;
            CHECK(HidP_GetData(HidP_Input, data, &dc, ppd, r, size) == HIDP_STATUS_SUCCESS && dc == 5);
            CHECK(data[0].On && data[1].DataIndex == 4 && data[2].RawValue == 127);
            CHECK(HidP_GetUsages(HidP_Input, 9, 0, usages, &len, ppd, r, size) == HIDP_STATUS_SUCCESS);
            CHECK(len == 2 && usages[0] == 1 && usages[1] == 5);
            found |= 1;
        } else {
            CHECK(caps.Usage == 6 && buttons[1].UsagePage == 7);
            CHECK(HidP_MaxUsageListLength(HidP_Input, 7, ppd) == 14);
            r[1] = 2; r[3] = 4; r[4] = 4; r[5] = 22;
            CHECK(HidP_GetUsagesEx(HidP_Input, 0, pairs, &len, ppd, r, size) == HIDP_STATUS_SUCCESS);
            CHECK(len == 3 && pairs[0].Usage == 225 && pairs[1].Usage == 4);
            CHECK(pairs[2].UsagePage == 7 && pairs[2].Usage == 22);
            dc = 1;
            CHECK(HidP_GetData(HidP_Input, data, &dc, ppd, r, size) == HIDP_STATUS_BUFFER_TOO_SMALL && dc == 3);
            CHECK(HidP_GetData(HidP_Input, data, &dc, ppd, r, size) == HIDP_STATUS_SUCCESS && data[1].DataIndex == 11);
            found |= 2;
        }
    }
    printf("QA hid parsed=%d checks=%d\n", found, passed);
    return found == 0 || found == 3 ? 0 : 2;
}

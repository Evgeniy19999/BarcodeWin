#include <windows.h>
#include <shlwapi.h>            // PathRemoveFileSpecW
#pragma comment(lib, "Shlwapi.lib")

#include <commctrl.h>           // TabControl
#pragma comment(lib, "Comctl32.lib")

#include <commdlg.h>
#pragma comment(lib, "Comdlg32.lib")

#include <gdiplus.h>
#pragma comment(lib, "Gdiplus.lib")
using namespace Gdiplus;

#include <ShellScalingApi.h>
#pragma comment(lib, "Shcore.lib")

#include <string>
#include <vector>
#include <unordered_set>
#include <algorithm>
#include "resource.h"
#include "resource3.h"
#include "db.h"

// -------------------- IDs контролов --------------------
enum : int {
    IDC_TABS = 100,
    IDC_PANEL_REG = 200,

    IDC_ED_CODE = 300,
    IDC_ED_NAME = 301,
    IDC_ED_CAT = 302,
    IDC_ED_LOC = 303,

    IDC_BTN_GEN = 310,
    IDC_BTN_SAVE = 311,
    IDC_BTN_SAVEPNG = 312,
    IDC_BTN_PRINT = 313,
    IDC_BTN_LABEL = 314,

    IDC_BARCODE_VIEW = 320,

    IDC_PANEL_ISSUE = 400,
    IDC_ED_SCAN = 401,
    IDC_CB_ACTION = 402,
    IDC_ED_EMP = 403,
    IDC_ED_WHERE = 404,
    IDC_BTN_APPLY = 405,
    IDC_LIST_LOG = 406,

    IDC_PANEL_INV = 500,
    IDC_ED_INV_SCAN = 501,
    IDC_BTN_INV_CHECK = 502,
    IDC_LIST_INV = 503,
    IDC_LBL_OK = 504,
    IDC_LBL_MISS = 505,
    IDC_LBL_DUP = 506,
    IDC_BTN_INV_CLEAR = 507,
    IDC_BTN_INV_EXP = 508,

    IDC_PANEL_DB = 600,
    IDC_ED_DB_SEARCH = 601,
    IDC_BTN_DB_FIND = 602,
    IDC_LV_DB = 603,
    IDC_BTN_DB_EXP = 604,
    IDC_BTN_DB_DEL = 605
    
};

// -------------------- Прототипы --------------------
LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);

void CreateUI(HWND hwnd);
void ShowRegTab(HWND hwndParent, bool show);
std::string wstr_to_utf8(const std::wstring& w);

// пересылка WM_COMMAND с панели вверх
LRESULT CALLBACK PanelProc(HWND hPanel, UINT msg, WPARAM wParam, LPARAM lParam);
// сабкласс холста превью штрих-кода
LRESULT CALLBACK BarcodeProc(HWND hCtl, UINT msg, WPARAM wParam, LPARAM lParam);

// генерация и отрисовка Code128B
bool build_code128B(const std::string& data, std::vector<int>& modules, std::string& err);
void draw_barcode(HDC hdc, const RECT& rc, const std::vector<int>& modules);

bool save_barcode_png(const std::vector<int>& modules, int width, int height, const wchar_t* filePath);
bool print_barcode(const std::vector<int>& modules, HWND owner);
bool export_listbox_to_csv(HWND hList, const wchar_t* path);
bool print_label_58x30(const std::vector<int>&modules, HWND owner);

void CreateDbTabUI(HWND hwnd);
void DbTab_PopulateList(const std::string& q);
std::wstring utf8_to_wstr(const std::string& s);
bool export_db_to_csv(const std::vector<AssetRow>& rows, const wchar_t* path);
bool export_db_to_csv(const wchar_t* path);

void ui_init_font(HWND hwnd);
void ui_apply_font_to_children(HWND parent);

void inv_update_labels();


// -------------------- Глобальные --------------------
static WNDPROC g_PanelOldProc = nullptr;
static WNDPROC g_BarcodeOldProc = nullptr;
static HWND    g_hBarcodeView = nullptr;
static HWND    g_hPanelIssue = nullptr;
static std::vector<int> g_barcodeModules; // последовательность модулей (ширины)
static ULONG_PTR g_gdiplusToken = 0;
static HWND g_hPanelInv = nullptr;
static int inv_ok = 0, inv_miss = 0, inv_dup = 0;
static std::unordered_set<std::string> inv_seen;
static std::string g_lastCodeUtf8;
static std::wstring g_lastCodeW;
static HFONT g_hUIFont = nullptr;
static std::vector<AssetRow> g_dbRows;
static int g_dbSortCol = 0;
static bool g_dbSortAsc = true;
static HWND g_hMain = nullptr;
static std::string csv_escape(const std::string& s);
HINSTANCE g_hInst;

// New
static std::wstring wtrim(std::wstring s) {
    auto notsp = [](wchar_t c) { return c != L' ' && c != L'\t' && c != L'\r' && c != L'\n'; };
    size_t a = 0, b = s.size();
    while (a < b && !notsp(s[a])) ++a;
    while (b > a && !notsp(s[b - 1])) --b;
    return s.substr(a, b - a);
}

void ui_init_font(HWND hwnd) {
    if (g_hUIFont) return;
    HDC hdc = GetDC(hwnd);
    int dpiY = GetDeviceCaps(hdc, LOGPIXELSY);
    ReleaseDC(hwnd, hdc);

    int height = -MulDiv(9, dpiY, 72);
    g_hUIFont = CreateFontW(height, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        FF_SWISS, L"Segoe UI");
}

static BOOL CALLBACK _SetFontEnumProc(HWND child, LPARAM) {
    if (g_hUIFont) SendMessageW(child, WM_SETFONT, (WPARAM)g_hUIFont, TRUE);
    return TRUE;
}

void ui_apply_font_to_children(HWND parent) {
    if (!parent) return;
    EnumChildWindows(parent, _SetFontEnumProc, 0);
    if (g_hUIFont) SendMessageW(parent, WM_SETFONT, (WPARAM)g_hUIFont, TRUE);
}

// === Инвентаризация: обновление счётчиков на панели ===
void inv_update_labels() {
    if (!g_hPanelInv) return;

    wchar_t buf[64];

    wsprintfW(buf, L"Найдено: %d", inv_ok);
    SetWindowTextW(GetDlgItem(g_hPanelInv, IDC_LBL_OK), buf);

    wsprintfW(buf, L"Не в базе: %d", inv_miss);
    SetWindowTextW(GetDlgItem(g_hPanelInv, IDC_LBL_MISS), buf);

    wsprintfW(buf, L"Дубликаты: %d", inv_dup);
    SetWindowTextW(GetDlgItem(g_hPanelInv, IDC_LBL_DUP), buf);
}

// -------------------- Утилита конвертации --------------------
std::string wstr_to_utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s;
    if (len > 0) {
        s.resize(len);
        WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &s[0], len, nullptr, nullptr);
        s.resize(len - 1);
    }
    return s;
}
std::wstring utf8_to_wstr(const std::string& s) {
    if (s.empty()) return L"";
    int need = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w; w.resize(need);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], need);
    return w;
}

// -------------------- Точка входа --------------------
int APIENTRY wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nCmdShow) {

    g_hInst = hInst;

    if (SetProcessDpiAwareness(PROCESS_PER_MONITOR_DPI_AWARE) != S_OK) {
        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (auto p = (BOOL(WINAPI*)(void))GetProcAddress(user32, "SetProcessDPIAware")) {
            p();
        }
    }
    // Путь к app.db рядом с exe
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    PathRemoveFileSpecW(exePath);
    std::wstring dbPathW = std::wstring(exePath) + L"\\app.db";

    // UTF-16 -> UTF-8 для SQLite
    int len = WideCharToMultiByte(CP_UTF8, 0, dbPathW.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string dbPath;
    if (len > 0) {
        dbPath.resize(len);
        WideCharToMultiByte(CP_UTF8, 0, dbPathW.c_str(), -1, &dbPath[0], len, nullptr, nullptr);
        dbPath.resize(len - 1);
    }

    // TabControl и прочие common controls
    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_TAB_CLASSES | ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES };
    InitCommonControlsEx(&icc);

    // Инициализация БД + схема
    std::string err;
    if (!db_init(dbPath, err) || !db_prepare_schema(err)) {
        std::wstring werr(err.begin(), err.end());
        MessageBoxW(nullptr, (L"Не удалось инициализировать БД:\n" + werr).c_str(),
            L"Ошибка БД", MB_ICONERROR | MB_OK);
        return 1;
    }

    // Класс окна
    const wchar_t* CLASS_NAME = L"BarcodeWinClass";
    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = CLASS_NAME;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON, 32, 32, 0);
    RegisterClassW(&wc);
    

    // Окно
    HWND hwnd = CreateWindowExW(
        0, CLASS_NAME, L"BarcodeApp — Шаг 1 (Превью Code128B)",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 900, 600,
        nullptr, nullptr, hInst, nullptr
    );
    SetWindowTextW(hwnd, L"Код Мастер (v1.0)");

    g_hMain = hwnd;

    ShowWindow(hwnd, nCmdShow);
    RECT rc{}; GetWindowRect(hwnd, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    int x = (sw - w) / 2, y = (sh - h) / 2;
    MoveWindow(hwnd, x > 0 ? x : 0, y > 0 ? y : 0, w, h, TRUE);
    UpdateWindow(hwnd);
    SetForegroundWindow(hwnd);

    GdiplusStartupInput gpsi;
    if (GdiplusStartup(&g_gdiplusToken, &gpsi, nullptr) != Ok) {
        MessageBoxW(nullptr, L"Не удалось инициализировать GDI+.", L"Ошибка", MB_ICONERROR);
        return 1;
    }

    // UI
    CreateUI(hwnd);

    // Сообщения
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_gdiplusToken) GdiplusShutdown(g_gdiplusToken);

    return 0;
}

// -------------------- Создание интерфейса --------------------
void CreateUI(HWND hwnd) {
    // TabControl
    HWND hTabs = CreateWindowExW(0, WC_TABCONTROLW, L"",
        WS_CHILD | WS_CLIPSIBLINGS | WS_VISIBLE,
        10, 10, 860, 520, hwnd, (HMENU)IDC_TABS, GetModuleHandleW(nullptr), nullptr);

    TCITEMW ti{}; ti.mask = TCIF_TEXT;

    ti.pszText = const_cast<wchar_t*>(L"Регистрация");
    TabCtrl_InsertItem(hTabs, 0, &ti);

    ti.pszText = const_cast<wchar_t*>(L"Выдача/Возврат");
    TabCtrl_InsertItem(hTabs, 1, &ti);

    ti.pszText = const_cast<wchar_t*>(L"Инвентаризация");
    TabCtrl_InsertItem(hTabs, 2, &ti);

    // Панель для вкладки "Регистрация"
    HWND panel = CreateWindowExW(WS_EX_CLIENTEDGE, L"STATIC", L"",
        WS_CHILD | WS_VISIBLE,
        20, 50, 840, 460, hwnd, (HMENU)IDC_PANEL_REG, GetModuleHandleW(nullptr), nullptr);

    // Панель для вкладки "Выдача/Возврат"
    g_hPanelIssue = CreateWindowExW(WS_EX_CLIENTEDGE, L"STATIC", L"", // Добавлено в 15:15 и без WS_VISIBLE (временно)
        WS_CHILD,
        20, 50, 840, 460, hwnd, (HMENU)IDC_PANEL_ISSUE, GetModuleHandleW(nullptr), nullptr);
    // Панель для вкладки "Инвентаризация"
    g_hPanelInv = CreateWindowExW(WS_EX_CLIENTEDGE, L"STATIC", L"",
        WS_CHILD,
        20, 50, 840, 460, hwnd, (HMENU)IDC_PANEL_INV, GetModuleHandleW(nullptr), nullptr);
    ti.pszText = const_cast<wchar_t*>(L"База данных");
    TabCtrl_InsertItem(hTabs, 3, &ti);

    // Сабкласс панели — пересылать WM_COMMAND главному окну
    g_PanelOldProc = (WNDPROC)SetWindowLongPtrW(panel, GWLP_WNDPROC, (LONG_PTR)PanelProc);
    SetWindowLongPtrW(g_hPanelIssue, GWLP_WNDPROC, (LONG_PTR)PanelProc); // Добавлено в 15:20

    SetWindowLongPtrW(g_hPanelInv, GWLP_WNDPROC, (LONG_PTR)PanelProc);

    HICON hBig = (HICON)LoadIcon(g_hInst, MAKEINTRESOURCE(IDI_ICON1));
        
    HICON hSml = (HICON)LoadIcon(g_hInst, MAKEINTRESOURCE(IDI_ICON1));

    SendMessage(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hBig);
    SendMessage(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hSml);

    // Метки и поля
    CreateWindowExW(0, L"STATIC", L"Код (AST-YYYY-XXXXXX):",
        WS_CHILD | WS_VISIBLE, 20, 20, 220, 24, panel, nullptr, nullptr, nullptr);
    CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_READONLY,
        250, 20, 260, 24, panel, (HMENU)IDC_ED_CODE, nullptr, nullptr);

    CreateWindowExW(0, L"STATIC", L"Название:",
        WS_CHILD | WS_VISIBLE, 20, 60, 220, 24, panel, nullptr, nullptr, nullptr);
    CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        250, 60, 260, 24, panel, (HMENU)IDC_ED_NAME, nullptr, nullptr);

    CreateWindowExW(0, L"STATIC", L"Категория:",
        WS_CHILD | WS_VISIBLE, 20, 100, 220, 24, panel, nullptr, nullptr, nullptr);
    CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        250, 100, 260, 24, panel, (HMENU)IDC_ED_CAT, nullptr, nullptr);

    CreateWindowExW(0, L"STATIC", L"Место хранения:",
        WS_CHILD | WS_VISIBLE, 20, 140, 220, 24, panel, nullptr, nullptr, nullptr);
    CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        250, 140, 260, 24, panel, (HMENU)IDC_ED_LOC, nullptr, nullptr);

    CreateWindowExW(0, L"BUTTON", L"Сгенерировать код",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        530, 20, 160, 28, panel, (HMENU)IDC_BTN_GEN, nullptr, nullptr);

    CreateWindowExW(0, L"BUTTON", L"Сохранить",
        WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
        530, 60, 160, 32, panel, (HMENU)IDC_BTN_SAVE, nullptr, nullptr);

    CreateWindowExW(0, L"BUTTON", L"Сохранить PNG",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        530, 100, 160, 28, panel, (HMENU)IDC_BTN_SAVEPNG, nullptr, nullptr);

    CreateWindowExW(0, L"BUTTON", L"Печать",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        530, 135, 160, 28, panel, (HMENU)IDC_BTN_PRINT, nullptr, nullptr);

    CreateWindowExW(0, L"BUTTON", L"Печать 58x30 мм",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        530, 170, 160, 28, panel, (HMENU)IDC_BTN_LABEL, nullptr, nullptr);

    // Сканер + кнопка
    CreateWindowExW(0, L"STATIC", L"Штрих-код (сканер):",
        WS_CHILD | WS_VISIBLE, 20, 20, 160, 22, g_hPanelInv, nullptr, nullptr, nullptr);
    CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        190, 20, 260, 24, g_hPanelInv, (HMENU)IDC_ED_INV_SCAN, nullptr, nullptr);

    CreateWindowExW(0, L"BUTTON", L"Проверить",
        WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
        470, 20, 140, 30, g_hPanelInv, (HMENU)IDC_BTN_INV_CHECK, nullptr, nullptr);

    // Список результатов
    CreateWindowExW(0, L"STATIC", L"Результаты:", WS_CHILD | WS_VISIBLE, 20, 60, 100, 22, g_hPanelInv, nullptr, nullptr, nullptr);
    CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
        WS_CHILD | WS_VISIBLE | LBS_NOINTEGRALHEIGHT | WS_VSCROLL,
        20, 80, 790, 250, g_hPanelInv, (HMENU)IDC_LIST_INV, nullptr, nullptr);

    // Счетчики
    CreateWindowExW(0, L"STATIC", L"Найдено: 0", WS_CHILD | WS_VISIBLE, 20, 340, 160, 22, g_hPanelInv, (HMENU)IDC_LBL_OK, nullptr, nullptr);
    //CreateWindowExW(0, L"STATIC", L"Не в базе: 0", WS_CHILD | WS_VISIBLE, 200, 340, 160, 22, g_hPanelInv, (HMENU)IDC_LBL_MISS, nullptr, nullptr);
    CreateWindowExW(0, L"STATIC", L"Дубликаты: 0", WS_CHILD | WS_VISIBLE, 380, 340, 160, 22, g_hPanelInv, (HMENU)IDC_LBL_DUP, nullptr, nullptr);

    // Кнопки
    CreateWindowExW(0, L"BUTTON", L"Очистить",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        20, 370, 120, 30, g_hPanelInv, (HMENU)IDC_BTN_INV_CLEAR, nullptr, nullptr);

    /*CreateWindowExW(0, L"BUTTON", L"Экспорт CSV",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        160, 370, 140, 30, g_hPanelInv, (HMENU)IDC_BTN_INV_EXP, nullptr, nullptr);*/

    // База данных
    HWND hPanelDb = CreateWindowExW(WS_EX_CLIENTEDGE, L"STATIC", L"",
        WS_CHILD,
        20, 50, 840, 460, hwnd, (HMENU)IDC_PANEL_DB, GetModuleHandleW(nullptr), nullptr);

    SetWindowLongPtrW(hPanelDb, GWLP_WNDPROC, (LONG_PTR)PanelProc);

    CreateWindowExW(0, L"STATIC", L"Поиск:", WS_CHILD | WS_VISIBLE,
        20, 18, 60, 22, hPanelDb, nullptr, nullptr, nullptr);
    CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        80, 16, 300, 24, hPanelDb, (HMENU)IDC_ED_DB_SEARCH, nullptr, nullptr);
    CreateWindowExW(0, L"BUTTON", L"Найти",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        390, 16, 100, 24, hPanelDb, (HMENU)IDC_BTN_DB_FIND, nullptr, nullptr);

    CreateWindowExW(0, L"BUTTON", L"Экспорт CSV",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        500, 16, 120, 24, hPanelDb, (HMENU)IDC_BTN_DB_EXP, nullptr, nullptr);

    CreateWindowExW(0, L"BUTTON", L"Удалить",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        630, 16, 100, 24, hPanelDb, (HMENU)IDC_BTN_DB_DEL, nullptr, nullptr); // new 12:57

    HWND hList = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SHOWSELALWAYS,
        20, 50, 800, 380, hPanelDb, (HMENU)IDC_LV_DB, GetModuleHandleW(nullptr), nullptr);

    ListView_SetExtendedListViewStyle(hList, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);

    LVCOLUMNW col{}; col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
    auto addCol = [&](int i, int w, const wchar_t* t) {
        col.pszText = const_cast<wchar_t*>(t); col.cx = w; col.iSubItem = i; ListView_InsertColumn(hList, i, &col);
        };
    addCol(0, 140, L"Код");
    addCol(1, 220, L"Название");
    addCol(2, 140, L"Категория");
    addCol(3, 150, L"Место");
    addCol(4, 140, L"Дата");
    addCol(5, 80, L"Активен");
    addCol(6, 90, L"Статус");
    addCol(7, 140, L"Сотрудник");
    addCol(8, 140, L"Где сейчас");
    addCol(9, 140, L"Когда");

    ShowWindow(hPanelDb, SW_HIDE);
    
    ShowWindow(g_hPanelInv, SW_HIDE);

    CreateWindowExW(0, L"STATIC", L"Штрих-код (сканер):", WS_CHILD | WS_VISIBLE, 20, 20, 160, 22, g_hPanelIssue, nullptr, nullptr, nullptr);
    CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        190, 20, 260, 24, g_hPanelIssue, (HMENU)IDC_ED_SCAN, nullptr, nullptr);

    CreateWindowExW(0, L"STATIC", L"Действие:", WS_CHILD | WS_VISIBLE, 20, 60, 160, 22, g_hPanelIssue, nullptr, nullptr, nullptr);
    HWND hAction = CreateWindowExW(0, WC_COMBOBOX, L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
        190, 60, 200, 200, g_hPanelIssue, (HMENU)IDC_CB_ACTION, nullptr, nullptr);
    SendMessageW(hAction, CB_ADDSTRING, 0, (LPARAM)L"Выдача");
    SendMessageW(hAction, CB_ADDSTRING, 0, (LPARAM)L"Возврат");
    SendMessageW(hAction, CB_SETCURSEL, 0, 0);

    SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APPICON)));
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APPICON)));

    CreateWindowExW(0, L"STATIC", L"Сотрудник:", WS_CHILD | WS_VISIBLE, 20, 100, 160, 22, g_hPanelIssue, nullptr, nullptr, nullptr);
    CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        190, 100, 260, 24, g_hPanelIssue, (HMENU)IDC_ED_EMP, nullptr, nullptr);

    CreateWindowExW(0, L"STATIC", L"Место:", WS_CHILD | WS_VISIBLE, 20, 140, 160, 22, g_hPanelIssue, nullptr, nullptr, nullptr);
    CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        190, 140, 260, 24, g_hPanelIssue, (HMENU)IDC_ED_WHERE, nullptr, nullptr);

    CreateWindowExW(0, L"BUTTON", L"Применить", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
        470, 20, 140, 30, g_hPanelIssue, (HMENU)IDC_BTN_APPLY, nullptr, nullptr);

    CreateWindowExW(0, L"STATIC", L"Лог:", WS_CHILD | WS_VISIBLE, 20, 190, 50, 22, g_hPanelIssue, nullptr, nullptr, nullptr);
    CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | LBS_NOINTEGRALHEIGHT | WS_VSCROLL,
        20, 210, 790, 220, g_hPanelIssue, (HMENU)IDC_LIST_LOG, nullptr, nullptr);

    SetFocus(GetDlgItem(GetDlgItem(hwnd, IDC_PANEL_REG), IDC_ED_NAME));

    // Рамка и холст превью
    CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_ETCHEDFRAME,
        30, 250, 720, 170, panel, nullptr, nullptr, nullptr);

    g_hBarcodeView = CreateWindowExW(0, L"STATIC", L"",
        WS_CHILD | WS_VISIBLE,
        40, 260, 700, 150, panel, (HMENU)IDC_BARCODE_VIEW, nullptr, nullptr);

    // Сабкласс холста превью
    g_BarcodeOldProc = (WNDPROC)SetWindowLongPtrW(g_hBarcodeView, GWLP_WNDPROC, (LONG_PTR)BarcodeProc);

    ShowRegTab(hwnd, true);

    ui_init_font(hwnd);
    ui_apply_font_to_children(GetDlgItem(hwnd, IDC_PANEL_REG));
    ui_apply_font_to_children(GetDlgItem(hwnd, IDC_PANEL_ISSUE));
    ui_apply_font_to_children(GetDlgItem(hwnd, IDC_PANEL_INV));
    ui_apply_font_to_children(GetDlgItem(hwnd, IDC_PANEL_DB));
    ui_apply_font_to_children(hwnd);

    InvalidateRect(hwnd, nullptr, TRUE);
    UpdateWindow(hwnd);

    ShowWindow(g_hPanelIssue, SW_HIDE); 

}

void ShowRegTab(HWND hwndParent, bool show) {
    HWND panel = GetDlgItem(hwndParent, IDC_PANEL_REG);
    ShowWindow(panel, show ? SW_SHOW : SW_HIDE);
}

bool export_listbox_to_csv(HWND hList, const wchar_t* path) {
    if (!hList || !path) return false;

    LRESULT count = SendMessageW(hList, LB_GETCOUNT, 0, 0);
    if (count == LB_ERR || count == 0) return false;

    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;

    DWORD written = 0;
    const BYTE bom[3] = { 0xEF, 0xBB, 0xBF };
    WriteFile(h, bom, 3, &written, nullptr);

    const char* header = "status_and_code\n";
    WriteFile(h, header, (DWORD)strlen(header), &written, nullptr);

    for (int i = 0; i < (int)count; ++i) {
        LRESULT len = SendMessageW(hList, LB_GETTEXTLEN, i, 0);
        if (len == LB_ERR) continue;
        std::wstring ws; ws.resize((size_t)len);

        // Текст
        SendMessageW(hList, LB_GETTEXT, i, (LPARAM)ws.data());

        int need = WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), -1, nullptr, 0, nullptr, nullptr);
        if (need <= 0) continue;
        std::string s; s.resize((size_t)need);
        WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), -1, &s[0], need, nullptr, nullptr);

        if (!s.empty() && s.back() == '\0') s.pop_back();
        for (char& c : s) if (c == '\r' || c == '\n') c = ' ';

        s += "\n";
        WriteFile(h, s.data(), (DWORD)s.size(), &written, nullptr);
    }

    CloseHandle(h);
    return true;
}

bool export_db_to_csv(const std::vector<AssetRow>& rows, const wchar_t* path) {
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wr;

    const BYTE bom[3] = { 0xEF,0xBB,0xBF };
    WriteFile(h, bom, 3, &wr, nullptr);
    const char* header = "code,name,category,location,created_at,is_active\n";
    WriteFile(h, header, (DWORD)strlen(header), &wr, nullptr);

    auto esc = [](const std::string& s) {
        std::string t; t.reserve(s.size() + 2);
        t.push_back('"');
        for (char c : s) { if (c == '"') t.push_back('"'); t.push_back(c); }
        t.push_back('"');
        return t;
        };

    for (const auto& r : rows) {
        std::string line = esc(r.code) + "," + esc(r.name) + "," + esc(r.category) + "," +
            esc(r.location) + "," + esc(r.created_at) + "," + (r.is_active ? "1" : "0") + "\n";
        WriteFile(h, line.data(), (DWORD)line.size(), &wr, nullptr);
    }
    CloseHandle(h);
    return true;
}

void DbTab_PopulateList(const std::string& q) {
    HWND panel = GetDlgItem(g_hMain, IDC_PANEL_DB);
    if (!panel) return;
    HWND lv = GetDlgItem(panel, IDC_LV_DB);
    if (!lv) return;

    std::string err;
    if (!db_list_assets(q, g_dbRows, err)) {
        MessageBoxW(panel, L"Ошибка чтения базы.", L"БД", MB_ICONERROR);
        return;
    }

    // сортировка текущим столбцом
    auto lessBy = [&](const AssetRow& a, const AssetRow& b)->bool {
        auto cmpS = [](const std::string& x, const std::string& y) { return _stricmp(x.c_str(), y.c_str()) < 0; };
        switch (g_dbSortCol) {
        case 0: return cmpS(a.code, b.code);
        case 1: return cmpS(a.name, b.name);
        case 2: return cmpS(a.category, b.category);
        case 3: return cmpS(a.location, b.location);
        case 4: return cmpS(a.created_at, b.created_at);
        case 5: return a.is_active < b.is_active;
        default: return cmpS(a.code, b.code);
        }
        };
    std::sort(g_dbRows.begin(), g_dbRows.end(), [&](const AssetRow& a, const AssetRow& b) {
        bool res = lessBy(a, b);
        return g_dbSortAsc ? res : !res;
        });

    ListView_DeleteAllItems(lv);

    LVITEMW it{}; it.mask = LVIF_TEXT;
    for (int i = 0; i < (int)g_dbRows.size(); ++i) {
        const auto& r = g_dbRows[i];
        std::wstring w0 = utf8_to_wstr(r.code);
        std::wstring w1 = utf8_to_wstr(r.name);
        std::wstring w2 = utf8_to_wstr(r.category);
        std::wstring w3 = utf8_to_wstr(r.location);
        std::wstring w4 = utf8_to_wstr(r.created_at);
        std::wstring w5 = r.is_active ? L"Да" : L"Нет";
        std::wstring wact = utf8_to_wstr(r.last_action);
        std::wstring wemp = utf8_to_wstr(r.last_emp);
        std::wstring wloc = utf8_to_wstr(r.last_loc);
        std::wstring wts = utf8_to_wstr(r.last_ts);

        it.iItem = i; it.iSubItem = 0; it.pszText = const_cast<wchar_t*>(w0.c_str());
        int idx = ListView_InsertItem(lv, &it);
        ListView_SetItemText(lv, idx, 1, const_cast<wchar_t*>(w1.c_str()));
        ListView_SetItemText(lv, idx, 2, const_cast<wchar_t*>(w2.c_str()));
        ListView_SetItemText(lv, idx, 3, const_cast<wchar_t*>(w3.c_str()));
        ListView_SetItemText(lv, idx, 4, const_cast<wchar_t*>(w4.c_str()));
        ListView_SetItemText(lv, idx, 5, const_cast<wchar_t*>(w5.c_str()));
        ListView_SetItemText(lv, idx, 6, const_cast<wchar_t*>(wact.c_str()));
        ListView_SetItemText(lv, idx, 7, const_cast<wchar_t*>(wemp.c_str()));
        ListView_SetItemText(lv, idx, 8, const_cast<wchar_t*>(wloc.c_str()));
        ListView_SetItemText(lv, idx, 9, const_cast<wchar_t*>(wts.c_str()));
    }
}

// Экранируем ; и " для CSV и всегда берем поле в кавычки
static std::string csv_escape(const std::string& s) {
    std::string out; out.reserve(s.size() + 8);
    out.push_back('"');
    for (char c : s) {
        if (c == '"') out += "\"\""; else out.push_back(c);
    }
    out.push_back('"');
    return out;
}

// Экспорт текущей таблицы БД (то, что в g_dbRows после DbTab_PopulateList) в CSV UTF-8 с BOM
bool export_db_to_csv(const wchar_t* path) {
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;

    // Excel любит UTF-8 с BOM
    const BYTE bom[3] = { 0xEF, 0xBB, 0xBF };
    DWORD written = 0;
    WriteFile(h, bom, 3, &written, nullptr);

    auto writeln = [&](const std::string& line) {
        DWORD w = 0;
        WriteFile(h, line.data(), (DWORD)line.size(), &w, nullptr);
        WriteFile(h, "\r\n", 2, &w, nullptr);
        };

    
    writeln(u8"Код;Название;Категория;Место (база);Статус;Сотрудник;Где сейчас;Когда;Создан");

    
    for (const auto& r : g_dbRows) {
        std::string line;
        line.reserve(256);
        auto add = [&](const std::string& f, bool last = false) {
            line += csv_escape(f);
            line += last ? "" : ";";
            };

        add(r.code);
        add(r.name);
        add(r.category);
        add(r.location); // из assets
        add(r.last_action); // из movements (последнее)
        add(r.last_emp);
        add(r.last_loc);
        add(r.last_ts);
        add(r.created_at, true);

        writeln(line);
    }

    CloseHandle(h);
    return true;
}




// -------------------- Панель: пересылаем WM_COMMAND ---------------------
LRESULT CALLBACK PanelProc(HWND hPanel, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_COMMAND) {
        return SendMessage(GetParent(hPanel), WM_COMMAND, wParam, lParam);
    }
    return CallWindowProcW(g_PanelOldProc, hPanel, msg, wParam, lParam);
}

// -------------------- Холст превью: рисуем штрих-код --------------------
LRESULT CALLBACK BarcodeProc(HWND hCtl, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hCtl, &ps);
        RECT rc; GetClientRect(hCtl, &rc);
        draw_barcode(hdc, rc, g_barcodeModules);
        EndPaint(hCtl, &ps);
        return 0;
    }
    return CallWindowProcW(g_BarcodeOldProc, hCtl, msg, wParam, lParam);
}

// -------------------------- Окно: обработчики ---------------------------
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_NOTIFY: {
        LPNMHDR hdr = (LPNMHDR)lParam;
        if (hdr->idFrom == IDC_TABS && hdr->code == TCN_SELCHANGE) {
            int sel = TabCtrl_GetCurSel(GetDlgItem(hwnd, IDC_TABS));
            ShowRegTab(hwnd, sel == 0);
            ShowWindow(g_hPanelIssue, (sel == 1) ? SW_SHOW : SW_HIDE);
            ShowWindow(g_hPanelInv, (sel == 2) ? SW_SHOW : SW_HIDE);
            ShowWindow(GetDlgItem(hwnd, IDC_PANEL_DB), (sel == 3) ? SW_SHOW : SW_HIDE);

            if (sel == 1) SetFocus(GetDlgItem(g_hPanelIssue, IDC_ED_SCAN));
            if (sel == 2) SetFocus(GetDlgItem(g_hPanelInv, IDC_ED_INV_SCAN));
            if (sel == 3) {
                DbTab_PopulateList(std::string{});
                SetFocus(GetDlgItem(hwnd, IDC_ED_DB_SEARCH));
            }
            return 0;
        }
        if (hdr->idFrom == IDC_LV_DB && hdr->code == LVN_COLUMNCLICK) {
            auto* p = (NMLISTVIEW*)lParam;
            int col = p->iSubItem;
            if (g_dbSortCol == col) g_dbSortAsc = !g_dbSortAsc; else { g_dbSortCol = col; g_dbSortAsc = true; }

            wchar_t wq[256]{}; GetWindowTextW(GetDlgItem(hwnd, IDC_ED_DB_SEARCH), wq, 256);
            DbTab_PopulateList(wstr_to_utf8(wq));
            return 0;
        }
        break;
    }

    case WM_GETMINMAXINFO: {
        auto mmi = (MINMAXINFO*)lParam;
        mmi->ptMinTrackSize.x = 800;
        mmi->ptMinTrackSize.y = 520;
        return 0;
    }

    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        HWND panel = GetDlgItem(hwnd, IDC_PANEL_REG);

        if (id == IDC_BTN_GEN) {
            // Сгенерировать новый код
            SYSTEMTIME st{}; GetLocalTime(&st);
            std::string code, err;
            g_lastCodeUtf8 = code;
            g_lastCodeW.assign(code.begin(), code.end());
            if (db_next_code_for_year(st.wYear, code, err)) {
                std::wstring wcode(code.begin(), code.end());
                SetWindowTextW(GetDlgItem(panel, IDC_ED_CODE), wcode.c_str());

                // Построить штрих-код и перерисовать превью
                std::string berr;
                if (build_code128B(code, g_barcodeModules, berr)) {
                    InvalidateRect(g_hBarcodeView, nullptr, TRUE);
                }
                else {
                    std::wstring werr(berr.begin(), berr.end());
                    MessageBoxW(hwnd, (L"Ошибка построения штрих-кода:\n" + werr).c_str(), L"ШК", MB_ICONERROR);
                }
            }
            else {
                std::wstring werr(err.begin(), err.end());
                MessageBoxW(hwnd, (L"Ошибка генерации кода:\n" + werr).c_str(), L"БД", MB_ICONERROR);
            }
            return 0;
        }

        if (id == IDC_BTN_APPLY) {
            wchar_t wcode[128]{}, wemp[128]{}, wloc[128]{};
            GetWindowTextW(GetDlgItem(g_hPanelIssue, IDC_ED_SCAN), wcode, 128);
            GetWindowTextW(GetDlgItem(g_hPanelIssue, IDC_ED_EMP), wemp, 128);
            GetWindowTextW(GetDlgItem(g_hPanelIssue, IDC_ED_WHERE), wloc, 128);

            std::string code = wstr_to_utf8(wcode);
            std::string emp = wstr_to_utf8(wemp);
            std::string loc = wstr_to_utf8(wloc);

            if (code.empty()) { MessageBoxW(hwnd, L"Отсканируйте/введите код.", L"Проверка", MB_OK | MB_ICONWARNING); return 0; }

            // Найти предмет
            int assetId = 0; std::string err;
            if (!db_find_asset_id_by_code(code, assetId, err) || assetId == 0) {
                std::wstring w = L"Код не найден: "; w += std::wstring(code.begin(), code.end());
                MessageBoxW(hwnd, w.c_str(), L"Ошибка", MB_OK | MB_ICONERROR);
                return 0;
            }

            // Сотрудник
            int empId = 0;
            if (!emp.empty() && !db_ensure_employee(emp, empId, err)) {
                std::wstring werr(err.begin(), err.end());
                MessageBoxW(hwnd, (L"Ошибка сотрудника:\n" + werr).c_str(), L"БД", MB_ICONERROR);
                return 0;
            }

            // Локация 
            int locId = 0;
            if (!loc.empty() && !db_ensure_location(loc, locId, err)) {
                std::wstring werr(err.begin(), err.end());
                MessageBoxW(hwnd, (L"Ошибка локации:\n" + werr).c_str(), L"БД", MB_ICONERROR);
                return 0;
            }

            // Действие
            int sel = (int)SendMessageW(GetDlgItem(g_hPanelIssue, IDC_CB_ACTION), CB_GETCURSEL, 0, 0);
            std::string action = (sel == 0) ? "issue" : "return";

            if (!db_add_movement(assetId, action, empId, locId, "", err)) {
                std::wstring werr(err.begin(), err.end());
                MessageBoxW(hwnd, (L"Ошибка записи движения:\n" + werr).c_str(), L"БД", MB_ICONERROR);
                return 0;
            }

            // Лог
            std::wstring wline = L"[OK] ";
            wline += (action == "issue") ? L"Выдача " : L"Возврат ";
            wline += std::wstring(code.begin(), code.end());
            SendMessageW(GetDlgItem(g_hPanelIssue, IDC_LIST_LOG), LB_ADDSTRING, 0, (LPARAM)wline.c_str());

            // Очистка
            SetWindowTextW(GetDlgItem(g_hPanelIssue, IDC_ED_SCAN), L"");
            SetFocus(GetDlgItem(g_hPanelIssue, IDC_ED_SCAN));
            return 0;
        }

        if (id == IDC_BTN_INV_CHECK) {
            wchar_t wcode[128]{};
            GetWindowTextW(GetDlgItem(g_hPanelInv, IDC_ED_INV_SCAN), wcode, 128);
            std::string code = wstr_to_utf8(wcode);

            while (!code.empty() && (code.back() == '\r' || code.back() == '\n' || code.back() == ' ' || code.back() == '\t'))  code.pop_back();
            if (code.empty()) return 0;

            if (inv_seen.find(code) != inv_seen.end()) {
                inv_dup++;
                std::wstring w = L"[Дубликат] "; w += std::wstring(code.begin(), code.end());
                SendMessageW(GetDlgItem(g_hPanelInv, IDC_LIST_INV), LB_ADDSTRING, 0, (LPARAM)w.c_str());
                inv_update_labels();
            }
            else {
                inv_seen.insert(code);
                int assetId = 0; std::string err;
                if (db_find_asset_id_by_code(code, assetId, err) && assetId > 0) {
                    inv_ok++;
                    std::wstring w = L"[OK] "; w += std::wstring(code.begin(), code.end());
                    SendMessageW(GetDlgItem(g_hPanelInv, IDC_LIST_INV), LB_ADDSTRING, 0, (LPARAM)w.c_str());
                }
                else {
                    inv_miss++;
                    std::wstring w = L"[Нет в базе] "; w += std::wstring(code.begin(), code.end());
                    SendMessageW(GetDlgItem(g_hPanelInv, IDC_LIST_INV), LB_ADDSTRING, 0, (LPARAM)w.c_str());
                }
                inv_update_labels();
            }
            SetWindowTextW(GetDlgItem(g_hPanelInv, IDC_ED_INV_SCAN), L"");
            SetFocus(GetDlgItem(g_hPanelInv, IDC_ED_INV_SCAN));
            return 0;
        }

        if (id == IDC_BTN_INV_CLEAR) {
            inv_ok = inv_miss = inv_dup = 0;
            inv_seen.clear();
            SendMessageW(GetDlgItem(g_hPanelInv, IDC_LIST_INV), LB_RESETCONTENT, 0, 0);
            inv_update_labels();
            SetWindowTextW(GetDlgItem(g_hPanelInv, IDC_ED_INV_SCAN), L"");
            SetFocus(GetDlgItem(g_hPanelInv, IDC_ED_INV_SCAN));
            return 0;
        }

        if (id == IDC_BTN_DB_FIND) {
            HWND panel = GetDlgItem(hwnd, IDC_PANEL_DB);
            if (!panel) return 0;

            wchar_t wq[256]{};
            GetWindowTextW(GetDlgItem(panel, IDC_ED_DB_SEARCH), wq, 256);

            std::string q = wstr_to_utf8(wq);
            DbTab_PopulateList(q);
            return 0;
        }

        if (id == IDC_BTN_DB_DEL) {
            HWND panel = GetDlgItem(hwnd, IDC_PANEL_DB);
            HWND lv = GetDlgItem(panel, IDC_LV_DB);
            int sel = ListView_GetNextItem(lv, -1, LVNI_SELECTED);
            if (sel == -1) {
                MessageBoxW(hwnd, L"Выберите инструмент для удаления.", L"Удаление", MB_ICONINFORMATION);
                return 0;
            }
            wchar_t wcode[128]{};
            ListView_GetItemText(lv, sel, 0, wcode, 128);
            std::wstring msg = L"Удалить запись с кодом \"" + std::wstring(wcode) + L"\" ?";
            if (MessageBoxW(hwnd, msg.c_str(), L"Подтверждение", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                std::string code = wstr_to_utf8(wcode);
                std::string err;
                if (db_delete_asset(code, err)) {
                    MessageBoxW(hwnd, L"Запись удалена.", L"Удаление", MB_ICONINFORMATION);
                    wchar_t wq[256]{};
                    GetWindowTextW(GetDlgItem(hwnd, IDC_ED_DB_SEARCH), wq, 256);
                    DbTab_PopulateList(wstr_to_utf8(wq));
                }
                else {
                    std::wstring werr = utf8_to_wstr(err);
                    MessageBoxW(hwnd, (L"Ошибка удаления:\n" + werr).c_str(), L"Удаление", MB_ICONERROR);
                }
            }
            return 0;
        }

        if (id == IDC_BTN_SAVE) {
            wchar_t wcode[64]{}, wname[256]{}, wcat[128]{}, wloc[128]{}, wcodeBuf[128]{};
            GetWindowTextW(GetDlgItem(panel, IDC_ED_CODE), wcode, 64);
            GetWindowTextW(GetDlgItem(panel, IDC_ED_NAME), wname, 256);
            GetWindowTextW(GetDlgItem(panel, IDC_ED_CAT), wcat, 128);
            GetWindowTextW(GetDlgItem(panel, IDC_ED_LOC), wloc, 128);
            GetWindowTextW(GetDlgItem(panel, IDC_ED_CODE), wcodeBuf, 128);

            if (wname[0] == 0) {
                MessageBoxW(hwnd, L"Введите название.", L"Проверка", MB_OK | MB_ICONWARNING);
                return 0;
            }
            if (wcode[0] == 0) {
                SYSTEMTIME st{}; GetLocalTime(&st);
                std::string err, code;
                if (!db_next_code_for_year(st.wYear, code, err)) {
                    std::wstring werr(err.begin(), err.end());
                    MessageBoxW(hwnd, (L"Ошибка генерации кода:\n" + werr).c_str(), L"БД", MB_ICONERROR);
                    return 0;
                }
                std::wstring wcode2(code.begin(), code.end());
                SetWindowTextW(GetDlgItem(panel, IDC_ED_CODE), wcode2.c_str());
                lstrcpynW(wcode, wcode2.c_str(), 64);
            }

            std::string code = wstr_to_utf8(wcode);
            std::string name = wstr_to_utf8(wname);
            std::string cat = wstr_to_utf8(wcat);
            std::string loc = wstr_to_utf8(wloc);
            //std::wstring wcode = (wcodeBuf);
            //std::string code = wstr_to_utf8(wcode);

            g_lastCodeUtf8 = code;
            g_lastCodeW.assign(code.begin(), code.end());


            int locId = 0; std::string err;
            if (!db_ensure_location(loc, locId, err)) {
                std::wstring werr(err.begin(), err.end());
                MessageBoxW(hwnd, (L"Ошибка локации:\n" + werr).c_str(), L"БД", MB_ICONERROR);
                return 0;
            }
            if (!db_insert_asset(code, name, cat, locId, err)) {
                std::wstring werr(err.begin(), err.end());
                MessageBoxW(hwnd, (L"Ошибка сохранения:\n" + werr).c_str(), L"БД", MB_ICONERROR);
                return 0;
            }

            int existsId = 0;
            if (db_find_asset_id_by_code(code, existsId, err) && existsId > 0) {
                MessageBoxW(hwnd, L"Сохранение выполнено.", L"Проверка", MB_ICONWARNING);
                return 0;
            }

            HWND tabs = GetDlgItem(hwnd, IDC_TABS);
            if (tabs && TabCtrl_GetCurSel(tabs) == 3) {
                DbTab_PopulateList(std::string{});
            }

            // Превью по сохранённому коду
            std::string berr;
            if (build_code128B(code, g_barcodeModules, berr)) {
                InvalidateRect(g_hBarcodeView, nullptr, TRUE);
            }

            MessageBoxW(hwnd, L"Сохранено.", L"OK", MB_OK | MB_ICONINFORMATION);
            SetWindowTextW(GetDlgItem(panel, IDC_ED_NAME), L"");
            SetWindowTextW(GetDlgItem(panel, IDC_ED_CAT), L"");



            return 0;

        }

        if (id == IDC_BTN_DB_EXP) {
            // диалог сохранения
            wchar_t file[MAX_PATH] = L"assets.csv";
            OPENFILENAMEW ofn{ sizeof(ofn) };
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = L"CSV файлы (*.csv)\0*.csv\0Все файлы (*.*)\0*.*\0";
            ofn.nFilterIndex = 1;
            ofn.lpstrFile = file;
            ofn.nMaxFile = MAX_PATH;
            ofn.lpstrDefExt = L"csv";
            ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;

            if (GetSaveFileNameW(&ofn)) {
                // гарантируем, что выгружаем актуальный набор — перечитаем с текущим поисковым запросом
                HWND panel = GetDlgItem(hwnd, IDC_PANEL_DB);
                wchar_t wq[256]{};
                GetWindowTextW(GetDlgItem(panel, IDC_ED_DB_SEARCH), wq, 256);
                DbTab_PopulateList(wstr_to_utf8(wq)); // обновили g_dbRows

                bool ok = export_db_to_csv(file);
                MessageBoxW(hwnd,
                    ok ? L"Экспорт завершён." : L"Не удалось сохранить CSV.",
                    L"Экспорт CSV", ok ? MB_ICONINFORMATION : MB_ICONERROR);
            }
            return 0;
        }

        if (id == IDC_BTN_LABEL) {
            if (g_barcodeModules.empty()) {
                MessageBoxW(hwnd, L"Сначала сгенерируйте код.", L"Этикетка", MB_ICONWARNING);
                return 0;
            }
            if (!print_label_58x30(g_barcodeModules, hwnd)) {
                MessageBoxW(hwnd, L"Печать отменена или произошла ошибка.", L"Этикетка", MB_ICONWARNING);
            }
            return 0;
        }

        if (id == IDC_BTN_SAVEPNG) {
            if (g_barcodeModules.empty()) {
                MessageBoxW(hwnd, L"Сначала сгенерируйте код.", L"Штрих-код", MB_ICONWARNING);
                return 0;
            }
            wchar_t file[MAX_PATH] = L"barcode.png";
            OPENFILENAMEW ofn{ sizeof(ofn) };
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = L"PNG Image (*.png)\0*.png\0\0";
            ofn.lpstrDefExt = L"png";
            ofn.lpstrFile = file;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
            if (GetSaveFileNameW(&ofn)) {
                if (!save_barcode_png(g_barcodeModules, 1000, 300, file))
                    MessageBoxW(hwnd, L"Не удалось сохранить PNG.", L"Ошибка", MB_ICONERROR);
                else
                    MessageBoxW(hwnd, L"PNG сохранён.", L"OK", MB_OK | MB_ICONINFORMATION);
            }
            return 0;
        }

        if (id == IDC_BTN_PRINT) {
            if (g_barcodeModules.empty()) {
                MessageBoxW(hwnd, L"Сначала сгенерируйте код.", L"Штрих-код", MB_ICONWARNING);
                return 0;
            }
            if (!print_barcode(g_barcodeModules, hwnd))
                MessageBoxW(hwnd, L"Печать отменена или произошла ошибка.", L"Печать", MB_ICONWARNING);
            return 0;
        }

        break;
    }

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// -------------------------- Code128B: таблица и реализация -------------------------
static const int CODE128_PATTERNS[109][6] = {
    {2,1,2,2,2,2},{2,2,2,1,2,2},{2,2,2,2,2,1},{1,2,1,2,2,3},{1,2,1,3,2,2},{1,3,1,2,2,2},
    {1,2,2,2,1,3},{1,2,2,3,1,2},{1,3,2,2,1,2},{2,2,1,2,1,3},{2,2,1,3,1,2},{2,3,1,2,1,2},
    {1,1,2,2,3,2},{1,2,2,1,3,2},{1,2,2,2,3,1},{1,1,3,2,2,2},{1,2,3,1,2,2},{1,2,3,2,2,1},
    {2,2,3,2,1,1},{2,2,1,1,3,2},{2,2,1,2,3,1},{2,1,3,2,1,2},{2,2,3,1,1,2},{3,1,2,1,3,1},
    {3,1,1,2,2,2},{3,2,1,1,2,2},{3,2,1,2,2,1},{3,1,2,2,1,2},{3,2,2,1,1,2},{3,2,2,2,1,1},
    {2,1,2,1,2,3},{2,1,2,3,2,1},{2,3,2,1,2,1},{1,1,1,3,2,3},{1,3,1,1,2,3},{1,3,1,3,2,1},
    {1,1,2,3,1,3},{1,3,2,1,1,3},{1,3,2,3,1,1},{2,1,1,3,1,3},{2,3,1,1,1,3},{2,3,1,3,1,1},
    {1,1,2,1,3,3},{1,1,2,3,3,1},{1,3,2,1,3,1},{1,1,3,1,2,3},{1,1,3,3,2,1},{1,3,3,1,2,1},
    {3,1,3,1,2,1},{2,1,1,3,3,1},{2,3,1,1,3,1},{2,1,3,1,1,3},{2,1,3,3,1,1},{2,1,3,1,3,1},
    {3,1,1,1,2,3},{3,1,1,3,2,1},{3,3,1,1,2,1},{3,1,2,1,1,3},{3,1,2,3,1,1},{3,3,2,1,1,1},
    {3,1,4,1,1,1},{2,2,1,4,1,1},{4,3,1,1,1,1},{1,1,1,2,2,4},{1,1,1,4,2,2},{1,2,1,1,2,4},
    {1,2,1,4,2,1},{1,4,1,1,2,2},{1,4,1,2,2,1},{1,1,2,2,1,4},{1,1,2,4,1,2},{1,2,2,1,1,4},
    {1,2,2,4,1,1},{1,4,2,1,1,2},{1,4,2,2,1,1},{2,4,1,2,1,1},{2,2,1,1,1,4},{4,1,3,1,1,1},
    {2,4,1,1,1,2},{1,3,4,1,1,1},{1,1,1,2,4,2},{1,2,1,1,4,2},{1,2,1,2,4,1},{1,1,4,2,1,2},
    {1,2,4,1,1,2},{1,2,4,2,1,1},{4,1,1,2,1,2},{4,2,1,1,1,2},{4,2,1,2,1,1},{2,1,2,1,4,1},
    {2,1,4,1,2,1},{4,1,2,1,2,1},{1,1,1,1,4,3},{1,1,1,3,4,1},{1,3,1,1,4,1},{1,1,4,1,1,3},
    {1,1,4,3,1,1},{4,1,1,1,1,3},{4,1,1,3,1,1},{1,1,3,1,4,1},{1,1,4,1,3,1},{3,1,1,1,4,1},
    {4,1,1,1,3,1},{2,1,1,4,1,2},{2,1,1,2,1,4},{2,1,1,2,3,2},
    {2,3,3,1,1,1},
    {2,1,3,3,1,1},
    {2,1,1,3,3,1},
};

bool build_code128B(const std::string& data, std::vector<int>& out, std::string& err) {
    if (data.empty()) { err = "Пустая строка"; return false; }
    for (unsigned char c : data) {
        if (c < 32 || c > 126) { err = "Недопустимый символ для Code128B"; return false; }
    }

    out.clear();
    auto append = [&](int code) { for (int i = 0; i < 6; ++i) out.push_back(CODE128_PATTERNS[code][i]); };

    // START B
    append(104);
    int checksum = 104;

    // Данные
    for (size_t i = 0; i < data.size(); ++i) {
        int code = (int)data[i] - 32; // B: ASCII-32
        append(code);
        checksum += code * (int)(i + 1);
    }

    // Чексумма
    int chk = checksum % 103;
    append(chk);

    // STOP: 7 элементов (последний — штрих шириной 2)
    int stop7[7] = { 2,3,3,1,1,1,2 };
    for (int i = 0; i < 7; ++i) out.push_back(stop7[i]);

    return true;
}

void draw_barcode(HDC hdc, const RECT& rc, const std::vector<int>& modules) {
    HBRUSH hb = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(hdc, &rc, hb); DeleteObject(hb);

    if (modules.empty()) return;

    int totalUnits = 0;
    for (int w : modules) totalUnits += w;

    const int margin = 10;
    int availW = (rc.right - rc.left) - margin * 2;
    int availH = (rc.bottom - rc.top) - margin * 2;
    if (availW <= 0 || availH <= 0) return;

    double pxPerUnit = (double)availW / totalUnits;
    int barH = availH;

    int x = rc.left + margin;
    bool isBar = true;
    HBRUSH hBar = CreateSolidBrush(RGB(0, 0, 0));
    for (int w : modules) {
        int wpx = (int)(w * pxPerUnit + 0.5);
        if (wpx <= 0) wpx = 1;
        if (isBar) {
            RECT r{ x, rc.top + margin, x + wpx, rc.top + margin + barH };
            FillRect(hdc, &r, hBar);
        }
        x += wpx;
        isBar = !isBar;
    }
    DeleteObject(hBar);

    if (!g_lastCodeW.empty()) {
        int margin = 10;
        RECT rcText = rc;
        rcText.top = rc.bottom - margin - 24;

        HFONT hFont = (HFONT)CreateFontW(
            18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
            FF_SWISS, L"Arial");
        HFONT hOld = (HFONT)SelectObject(hdc, hFont);
        SetBkMode(hdc, TRANSPARENT);

        SIZE sz{};
        GetTextExtentPoint32W(hdc, g_lastCodeW.c_str(), (int)g_lastCodeW.size(), &sz);
        int x = rc.left + (rc.right - rc.left - sz.cx) / 2;
        int y = rc.bottom - sz.cy - 4;
        if (y < rc.top) y = rc.top;
        TextOutW(hdc, x, y, g_lastCodeW.c_str(), (int)g_lastCodeW.size());

        SelectObject(hdc, hOld);
        DeleteObject(hFont);
    }
}

// Сохранение PNG
bool save_barcode_png(const std::vector<int>& modules, int width, int height, const wchar_t* filePath) {
    if (modules.empty()) return false;

    Bitmap bmp(width, height, PixelFormat32bppARGB);
    Graphics g(&bmp);
    g.Clear(Color(255, 255, 255, 255));

    // Рассчет масштабов
    int total = 0; for (int w : modules) total += w;
    int margin = 10;
    Rect rc(margin, margin, width - margin * 2, height - margin * 2);
    if (rc.Width <= 0 || rc.Height <= 0 || total <= 0) return false;

    double pxPerUnit = (double)rc.Width / total;
    int x = rc.X;
    bool isBar = true;

    SolidBrush black(Color(255, 0, 0, 0));
    for (int w : modules) {
        int wpx = (int)(w * pxPerUnit + 0.5);
        if (wpx <= 0) wpx = 1;
        if (isBar) g.FillRectangle(&black, x, rc.Y, wpx, rc.Height);
        x += wpx;
        isBar = !isBar;
    }

    if (!g_lastCodeW.empty()) {
        FontFamily ff(L"Arial");
        Font f(&ff, 18, FontStyleRegular, UnitPixel);
        StringFormat sf;
        sf.SetAlignment(StringAlignmentCenter);
        SolidBrush brText(Color(255, 0, 0, 0));

        RectF rcf((REAL)rc.X, (REAL)(rc.Y + rc.Height - 26), (REAL)rc.Width, 22.0f);
        g.DrawString(g_lastCodeW.c_str(), (INT)g_lastCodeW.size(), &f, rcf, &sf, &brText);
    }

    // CLSID PNG - FIND
    CLSID pngClsid{};
    UINT num = 0, size = 0;
    GetImageEncodersSize(&num, &size);
    if (size == 0) return false;
    std::vector<BYTE> buf(size);
    auto p = (ImageCodecInfo*)buf.data();
    GetImageEncoders(num, size, p);
    for (UINT i = 0; i < num; i++) {
        if (wcscmp(p[i].MimeType, L"image/png") == 0) { pngClsid = p[i].Clsid; break; }
    }
    if (pngClsid == CLSID{}) return false;
    return bmp.Save(filePath, &pngClsid, nullptr) == Ok;
}

static inline int mm_to_px_x(double mm, int dpiX) { return (int)(mm / 25.4 * dpiX + 0.5); }
static inline int mm_to_px_y(double mm, int dpiY) { return (int)(mm / 25.4 * dpiY + 0.5); }

bool print_label_58x30(const std::vector<int>& modules, HWND owner) {
    if (modules.empty()) return false;

    PRINTDLGEXW pdx{};
    pdx.lStructSize = sizeof(pdx);
    pdx.hwndOwner = owner;
    pdx.Flags = PD_RETURNDC | PD_USEDEVMODECOPIESANDCOLLATE | PD_NOPAGENUMS | PD_NOSELECTION;
    pdx.nStartPage = START_PAGE_GENERAL;

    if (PrintDlgExW(&pdx) != S_OK || pdx.dwResultAction != PD_RESULT_PRINT) return false;

    HDC hdc = pdx.hDC;
    DOCINFO di{ sizeof(di), L"Barcode Label 58x30", nullptr, nullptr, 0 };
    if (StartDocW(hdc, &di) <= 0) { DeleteDC(hdc); return false; }
    StartPage(hdc);

    int dpiX = GetDeviceCaps(hdc, LOGPIXELSX);
    int dpiY = GetDeviceCaps(hdc, LOGPIXELSY);
    int pageW = GetDeviceCaps(hdc, HORZRES);
    int pageH = GetDeviceCaps(hdc, VERTRES);

    const double w_mm = 58.0;
    const double h_mm = 30.0;

    int lblW = mm_to_px_x(w_mm, dpiX);
    int lblH = mm_to_px_y(h_mm, dpiY);

    int marginX = mm_to_px_x(5.0, dpiX);
    int marginY = mm_to_px_y(5.0, dpiY);

    int x = (pageW - lblW) / 2;
    int y = (pageH - lblH) / 2;
    if (x < marginX) x = marginX;
    if (y < marginY) y = marginY;
    if (x + lblW > pageW - marginX) x = pageW - marginX - lblW;
    if (y + lblH > pageH - marginY) y = pageH - marginY - lblH;

    RECT rc{ x, y, x + lblW, y + lblH };

    HPEN pen = CreatePen(PS_SOLID, 1, RGB(200, 200, 200));
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(hdc, oldPen);
    DeleteObject(pen);

    RECT rcInner = rc;
    int inset = mm_to_px_y(3.0, dpiY);
    rcInner.left += inset;
    rcInner.right -= inset;
    rcInner.top += inset;
    rcInner.bottom -= inset;

    HBRUSH wb = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(hdc, &rcInner, wb);
    DeleteObject(wb);

    draw_barcode(hdc, rcInner, modules);

    EndPage(hdc);
    EndDoc(hdc);
    DeleteDC(hdc);
    return true;
}

// Печать
bool print_barcode(const std::vector<int>& modules, HWND owner) {
    if (modules.empty()) return false;

    PRINTDLGEXW pdx{};
    pdx.lStructSize = sizeof(pdx);
    pdx.hwndOwner = owner;
    pdx.Flags = PD_RETURNDC | PD_USEDEVMODECOPIESANDCOLLATE | PD_NOPAGENUMS | PD_NOSELECTION;
    pdx.nStartPage = START_PAGE_GENERAL;

    HRESULT hr = PrintDlgExW(&pdx);
    if (hr != S_OK || pdx.dwResultAction != PD_RESULT_PRINT) return false;

    HDC hdc = pdx.hDC;
    DOCINFOW di{ sizeof(di), L"Barcode Print", nullptr, nullptr, 0 };
    if (StartDocW(hdc, &di) <= 0) { DeleteDC(hdc); return false; }
    StartPage(hdc);

    int dpiX = GetDeviceCaps(hdc, LOGPIXELSX);
    int dpiY = GetDeviceCaps(hdc, LOGPIXELSY);
    int pageW = GetDeviceCaps(hdc, HORZRES);
    int pageH = GetDeviceCaps(hdc, VERTRES);

    int marginX = (int)(0.6 * dpiX);
    int marginY = (int)(0.6 * dpiY);

    RECT rc{ marginX, marginY, pageW - marginX, pageH - marginY };
    draw_barcode(hdc, rc, modules);

    EndPage(hdc);
    EndDoc(hdc);
    DeleteDC(hdc);
    
    return true;
}
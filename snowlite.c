#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>      // ERANGE：strtoll 溢出判定
#include <time.h>
#include <wincrypt.h>
#include "sqlite3.h"
#include <uxtheme.h>
#include <wchar.h>
#include <shellapi.h>
#include <shlobj.h>      // ILCreateFromPathW / SHOpenFolderAndSelectItems：打开文件所在文件夹并选中
#include <richedit.h>
#include <richole.h>    // IRichEditOleCallback：RichEdit 持有图元文件图片的前提
#include <wincodec.h>   // WIC：Win7 图片兼容层用它解码 PNG/JPEG、编码 PNG
#include <bcrypt.h>
#include <dbghelp.h>

#ifdef _MSC_VER
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "comdlg32.lib")
#endif

#ifndef STATUSCLASSNAMEW
#define STATUSCLASSNAMEW L"msctls_statusbar32"
#endif

// 资源 ID
#define ID_MENU_NEW       1001
#define ID_MENU_SAVE      1002
#define ID_MENU_DELETE    1003
#define ID_MENU_EXIT      1006
#define ID_MENU_HELP      1007
#define ID_MENU_ABOUT     1017
#define ID_MENU_MARK      1009
#define ID_MENU_DELETE_NOTE 1010
#define ID_MENU_ENCRYPT   1012
#define ID_LIST           101
#define ID_EDIT           102
#define ID_SEARCH         103
#define ID_TAG_FILTER     104
#define ID_TAG_EDIT       105
#define ID_STATUSBAR      106
#define ID_FIND_NEXT      107
#define ID_FIND_PREV      108
#define ID_MENU_INSERTFILE  1011
#define ID_EDIT_SELECT_ALL  1013
#define ID_EDIT_PASTE_PLAIN 1019
#define ID_MENU_READONLY  1014
#define ID_MENU_EXPORT_XML 1015
#define ID_MENU_IMPORT_XML 1016
#define ID_MENU_EXPORT_CSV 1021
#define ID_MENU_IMPORT_CSV 1022
#define ID_MENU_ADD_INTLINK 1023

#define ID_SEARCH_BUTTON  1101
#define ID_CASE_BUTTON    1008
#define ID_DB_SELECT       110
#define ID_MENU_COPY_TITLE 1018
#define ID_MENU_SAVE_FILE_AS  1020
/* 列表多选批量只读 */
#define ID_LIST_SET_READONLY   2110
#define ID_LIST_CLEAR_READONLY 2111

// 格式快捷键 ID
#define ID_FORMAT_FONT      1030   // 字体对话框 Ctrl+Alt+F
#define ID_FORMAT_COLOR     1031   // 文字颜色 Ctrl+Shift+C
#define ID_FORMAT_HIGHLIGHT 1032   // 高亮底色 Ctrl+Shift+H
#define ID_FORMAT_SUPERSCRIPT 1033 // 上标 Ctrl+Shift+P
#define ID_FORMAT_SUBSCRIPT   1034 // 下标 Ctrl+Shift+D
#define ID_FORMAT_BULLET_LIST 1035 // 项目符号 Ctrl+Shift+L
#define ID_INSERT_DATE  1036
#define ID_FORMAT_BOLD  1037        // 加粗 Ctrl+B
#define ID_INSERT_TODO  1038       // 待办事项
// ==================== 表格功能 ID ====================
#define ID_TABLE_INSERT   1050
#define ID_TABLE_ADD_ROW  1051
#define ID_TABLE_DEL_ROW  1052
#define ID_TABLE_ADD_COL  1053
#define ID_TABLE_DEL_COL  1054

// 数据库菜单 ID
#define ID_DB_NEW         2001
#define ID_DB_OPEN        2002
#define ID_DB_SHOWPATH    2003

// 定时器 ID
#define IDT_AUTOSAVE      999
#define IDT_AUTOSAVE_RESET 997
#define IDT_REFRESH_MARK  998
#define IDT_DECRYPT_REHIGHLIGHT 996
#define IDT_SEARCH_DEBOUNCE_BASE 20000

#define MAX_PASTE_IMAGE_BYTES (100 * 1024)
#define SEARCH_DEBOUNCE_MS 300
#define DIVIDER_LENGTH 50
#define SCHEMA_VERSION 1

#define MAX_NOTE_TITLE_LEN      256
#define MAX_SEARCH_KEYWORD_LEN  256
#define MAX_MATCH_POSITIONS     1024
#define MAX_ATTACHMENT_FILE_MB  500ULL
#define MAX_ATTACHMENT_FILE_BYTES (MAX_ATTACHMENT_FILE_MB * 1024ULL * 1024ULL)
#define AUTOSAVE_INTERVAL_MS    180000
#define AUTOSAVE_RESET_MS       2000
#define BACKFILL_SHUTDOWN_WAIT_MS 5000
#define DEFAULT_TABLE_TOTAL_WIDTH 9000
#define MAX_TABLE_ROWS          200
#define MAX_TABLE_COLUMNS       32
#define DEFAULT_EDIT_FONT_POINTS 12
#define DEFAULT_EDIT_FONT_HALF_POINTS (DEFAULT_EDIT_FONT_POINTS * 2)
#define DEFAULT_EDIT_FONT_TWIPS (DEFAULT_EDIT_FONT_POINTS * 20)
#define DEFAULT_EDIT_FONT_FACE_A "Microsoft YaHei"
#define DEFAULT_EDIT_FONT_FACE_W L"Microsoft YaHei"

// ==================== 待办事项常量 ====================
#define TODO_BOX_EMPTY   L'\x2610'   // ☐
#define TODO_BOX_CHECKED L'\x2611'   // ☑
#define TODO_INDENT      8           // 缩进8个半角空格（4个汉字宽度）
#define TODO_GAP         2           // ☐后2个半角空格（1个汉字宽度）
#define TODO_PREFIX_LEN  (TODO_INDENT + 1 + TODO_GAP)  // "        ☐  " = 11字符
#define TODO_COLOR_BLUE    RGB(0, 0, 200)
#define TODO_COLOR_DKRED   RGB(180, 0, 0)

// ==================== RichEdit 辅助函数 ====================
static inline void BuildDefaultEditCharacterFormat(CHARFORMAT2 *cf) {
    if (!cf) return;

    memset(cf, 0, sizeof(*cf));
    cf->cbSize = sizeof(*cf);
    cf->dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_CHARSET;
    cf->dwEffects = CFE_AUTOCOLOR;
    cf->yHeight = DEFAULT_EDIT_FONT_TWIPS;
    cf->bCharSet = GB2312_CHARSET;
    strncpy(cf->szFaceName, DEFAULT_EDIT_FONT_FACE_A, LF_FACESIZE - 1);
    cf->szFaceName[LF_FACESIZE - 1] = 0;
}

static inline void ApplyDefaultEditCharacterFormat(HWND hEdit) {
    if (!hEdit) return;

    LRESULT langOptions = SendMessage(hEdit, EM_GETLANGOPTIONS, 0, 0);
    langOptions &= ~(LRESULT)(IMF_AUTOFONT |
                             IMF_DUALFONT |
                             IMF_AUTOFONTSIZEADJUST);
    SendMessage(hEdit, EM_SETLANGOPTIONS, 0, (LPARAM)langOptions);

    CHARFORMAT2 cf;
    BuildDefaultEditCharacterFormat(&cf);
    SendMessage(hEdit, EM_SETCHARFORMAT, SCF_DEFAULT, (LPARAM)&cf);
    SendMessage(hEdit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
}

static inline void SetPlainEditTextWithDefaultFormat(HWND hEdit,
                                                     const WCHAR *text) {
    if (!hEdit) return;

    CHARFORMAT2 cf;
    SetWindowTextW(hEdit, text ? text : L"");
    BuildDefaultEditCharacterFormat(&cf);
    SendMessage(hEdit, EM_SETCHARFORMAT, SCF_DEFAULT, (LPARAM)&cf);
    SendMessage(hEdit, EM_SETCHARFORMAT, SCF_ALL, (LPARAM)&cf);
    SendMessage(hEdit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
}

static inline int GetCaretPosRich(HWND hEdit) {
    CHARRANGE cr = {0, 0};
    SendMessage(hEdit, EM_EXGETSEL, 0, (LPARAM)&cr);
    return cr.cpMin;
}

static inline void GetSelectionRich(HWND hEdit, int *start, int *end) {
    CHARRANGE cr = {0, 0};
    SendMessage(hEdit, EM_EXGETSEL, 0, (LPARAM)&cr);
    if (start) *start = cr.cpMin;
    if (end) *end = cr.cpMax;
}

static inline void SetSelectionRich(HWND hEdit, int start, int end) {
    CHARRANGE cr = {start, end};
    SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&cr);
    SendMessage(hEdit, EM_SCROLLCARET, 0, 0);
}

static BOOL g_hasSearchSelection = FALSE;
static CHARRANGE g_searchSelection = {-1, -1};

static void SetSearchSelection(HWND hEdit, int start, int end) {
    CHARRANGE actual;
    SetSelectionRich(hEdit, start, end);
    /* 回读实际选区：RichEdit 可能把落在域内的选区改写成整条域，
       记录真实值才能让 ClearSearchSelection 对得上并正确清除。 */
    actual.cpMin = start;
    actual.cpMax = end;
    SendMessage(hEdit, EM_EXGETSEL, 0, (LPARAM)&actual);
    g_searchSelection.cpMin = actual.cpMin;
    g_searchSelection.cpMax = actual.cpMax;
    g_hasSearchSelection = TRUE;
}

static void ClearSearchSelection(HWND hEdit) {
    CHARRANGE current = {0, 0};
    if (!hEdit || !g_hasSearchSelection) return;

    SendMessage(hEdit, EM_EXGETSEL, 0, (LPARAM)&current);
    if (current.cpMin == g_searchSelection.cpMin &&
        current.cpMax == g_searchSelection.cpMax) {
        current.cpMax = current.cpMin;
        SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&current);
    }

    g_searchSelection.cpMin = -1;
    g_searchSelection.cpMax = -1;
    g_hasSearchSelection = FALSE;
}

static void InvalidateSearchSelection(void) {
    g_searchSelection.cpMin = -1;
    g_searchSelection.cpMax = -1;
    g_hasSearchSelection = FALSE;
}

static inline void SelectAllRich(HWND hEdit) {
    CHARRANGE cr = {0, -1};
    SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&cr);
}

// ==================== 格式辅助函数 ====================
static inline void ToggleBold(HWND hEdit) {
    CHARFORMAT2 cf = {0};
    cf.cbSize = sizeof(CHARFORMAT2);
    cf.dwMask = CFM_BOLD;

    SendMessage(hEdit, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);

    cf.dwMask = CFM_BOLD;
    if (cf.dwEffects & CFE_BOLD) {
        cf.dwEffects &= ~CFE_BOLD;
    } else {
        cf.dwEffects |= CFE_BOLD;
    }

    SendMessage(hEdit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
    SetFocus(hEdit);
}

static inline void ToggleSuperScript(HWND hEdit) {
    CHARFORMAT2 cf = {0};
    cf.cbSize = sizeof(CHARFORMAT2);
    cf.dwMask = CFM_SUPERSCRIPT | CFM_SUBSCRIPT;

    SendMessage(hEdit, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);

    cf.dwMask = CFM_SUPERSCRIPT | CFM_SUBSCRIPT;
    if (cf.dwEffects & CFE_SUPERSCRIPT) {
        cf.dwEffects &= ~CFE_SUPERSCRIPT;
    } else {
        cf.dwEffects |= CFE_SUPERSCRIPT;
        cf.dwEffects &= ~CFE_SUBSCRIPT;
    }

    SendMessage(hEdit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
    SetFocus(hEdit);
}

static inline void ToggleSubScript(HWND hEdit) {
    CHARFORMAT2 cf = {0};
    cf.cbSize = sizeof(CHARFORMAT2);
    cf.dwMask = CFM_SUPERSCRIPT | CFM_SUBSCRIPT;

    SendMessage(hEdit, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);

    cf.dwMask = CFM_SUPERSCRIPT | CFM_SUBSCRIPT;
    if (cf.dwEffects & CFE_SUBSCRIPT) {
        cf.dwEffects &= ~CFE_SUBSCRIPT;
    } else {
        cf.dwEffects |= CFE_SUBSCRIPT;
        cf.dwEffects &= ~CFE_SUPERSCRIPT;
    }

    SendMessage(hEdit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
    SetFocus(hEdit);
}

// ==================== 颜色和高亮辅助函数 ====================
static inline void RichSetTextColor(HWND hEdit, COLORREF color) {
    CHARFORMAT2 cf = {0};
    cf.cbSize = sizeof(CHARFORMAT2);
    cf.dwMask = CFM_COLOR;
    cf.crTextColor = color;
    SendMessage(hEdit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
    SetFocus(hEdit);
}

// 显示字体对话框，设置字体/字号/颜色
static inline BOOL ShowFontDialog(HWND hEdit, HWND hwndOwner) {
    CHOOSEFONT cf = {0};
    LOGFONT lf = {0};
    CHARFORMAT2 cfCur = {0};
    
    // 获取屏幕 DPI 用于 twips ↔ 像素 转换
    HDC hdcScreen = GetDC(NULL);
    int dpiY = GetDeviceCaps(hdcScreen, LOGPIXELSY);
    ReleaseDC(NULL, hdcScreen);
    if (dpiY < 10 || dpiY > 960) dpiY = 96; // 安全回退（与 WM_CREATE 处一致）
    
    // 获取当前选区格式作为初始值
    cfCur.cbSize = sizeof(CHARFORMAT2);
    cfCur.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_BOLD | CFM_ITALIC | CFM_UNDERLINE | CFM_STRIKEOUT;
    SendMessage(hEdit, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cfCur);
    
    // 填充 LOGFONT 结构 (yHeight 是 twips，lfHeight 是像素)
    lf.lfHeight = -MulDiv(cfCur.yHeight, dpiY, 1440);
    lf.lfWeight = (cfCur.dwEffects & CFE_BOLD) ? FW_BOLD : FW_NORMAL;
    lf.lfItalic = (cfCur.dwEffects & CFE_ITALIC) ? TRUE : FALSE;
    lf.lfUnderline = (cfCur.dwEffects & CFE_UNDERLINE) ? TRUE : FALSE;
    lf.lfStrikeOut = (cfCur.dwEffects & CFE_STRIKEOUT) ? TRUE : FALSE;
    lf.lfCharSet = cfCur.bCharSet;
    lf.lfPitchAndFamily = cfCur.bPitchAndFamily;
    memcpy(lf.lfFaceName, cfCur.szFaceName, LF_FACESIZE - 1);
    lf.lfFaceName[LF_FACESIZE - 1] = 0;
    
    cf.lStructSize = sizeof(CHOOSEFONT);
    cf.hwndOwner = hwndOwner;
    cf.lpLogFont = &lf;
    cf.rgbColors = (cfCur.dwMask & CFM_COLOR)
        ? cfCur.crTextColor
        : GetSysColor(COLOR_WINDOWTEXT);
    cf.Flags = CF_INITTOLOGFONTSTRUCT | CF_EFFECTS | CF_SCREENFONTS | CF_NOVERTFONTS;
    
    if (ChooseFont(&cf)) {
        CHARFORMAT2 cfNew = {0};
        cfNew.cbSize = sizeof(CHARFORMAT2);
        cfNew.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_BOLD | CFM_ITALIC | CFM_UNDERLINE | CFM_STRIKEOUT;
        memcpy(cfNew.szFaceName, lf.lfFaceName, LF_FACESIZE - 1);
        cfNew.szFaceName[LF_FACESIZE - 1] = 0;
        cfNew.yHeight = MulDiv(-lf.lfHeight, 1440, dpiY);
        cfNew.crTextColor = cf.rgbColors;
        cfNew.bCharSet = lf.lfCharSet;
        cfNew.bPitchAndFamily = lf.lfPitchAndFamily;
        
        DWORD effects = 0;
        if (lf.lfWeight >= FW_BOLD) effects |= CFE_BOLD;
        if (lf.lfItalic) effects |= CFE_ITALIC;
        if (lf.lfUnderline) effects |= CFE_UNDERLINE;
        if (lf.lfStrikeOut) effects |= CFE_STRIKEOUT;
        cfNew.dwEffects = effects;
        
        SendMessage(hEdit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cfNew);
        SetFocus(hEdit);
        return TRUE;
    }
    return FALSE;
}

// 显示颜色对话框
static inline BOOL ShowColorDialog(HWND hEdit, HWND hwndOwner) {
    CHOOSECOLOR cc = {0};
    CHARFORMAT2 cfCur = {0};
    static COLORREF acrCustomColors[16] = {0};
    
    cfCur.cbSize = sizeof(CHARFORMAT2);
    cfCur.dwMask = CFM_COLOR;
    SendMessage(hEdit, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cfCur);
    
    cc.lStructSize = sizeof(CHOOSECOLOR);
    cc.hwndOwner = hwndOwner;
    cc.rgbResult = (cfCur.dwMask & CFM_COLOR) ? cfCur.crTextColor : RGB(0, 0, 0);
    cc.lpCustColors = (LPDWORD)acrCustomColors;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT | CC_ANYCOLOR;
    
    if (ChooseColor(&cc)) {
        RichSetTextColor(hEdit, cc.rgbResult);
        return TRUE;
    }
    return FALSE;
}

// 显示高亮底色选择对话框
static inline BOOL ShowHighlightDialog(HWND hEdit, HWND hwndOwner) {
    CHOOSECOLOR cc = {0};
    CHARFORMAT2 cfCur = {0};
    static COLORREF acrCustomColors[16] = {0};
    
    cfCur.cbSize = sizeof(CHARFORMAT2);
    cfCur.dwMask = CFM_BACKCOLOR;
    SendMessage(hEdit, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cfCur);
    
    cc.lStructSize = sizeof(CHOOSECOLOR);
    cc.hwndOwner = hwndOwner;
    cc.rgbResult = (cfCur.dwMask & CFM_BACKCOLOR) ? cfCur.crBackColor : RGB(255, 255, 150);
    cc.lpCustColors = (LPDWORD)acrCustomColors;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT | CC_ANYCOLOR;
    
    if (ChooseColor(&cc)) {
        CHARFORMAT2 cfNew = {0};
        cfNew.cbSize = sizeof(CHARFORMAT2);
        cfNew.dwMask = CFM_BACKCOLOR;
        cfNew.crBackColor = cc.rgbResult;
        SendMessage(hEdit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cfNew);
        SetFocus(hEdit);
        return TRUE;
    }
    return FALSE;
}

// ==================== RTF 流结构体定义 ====================
typedef struct RtfOutBuffer {
    char *data;
    size_t len;
    size_t cap;
    BOOL failed;
    BOOL overflow;   /* 超出 64MB 导出上限，区别于一般流错误 */
} RtfOutBuffer;

typedef struct RtfInBuffer {
    const char *data;
    size_t len;
    size_t pos;
} RtfInBuffer;

typedef struct {
    WCHAR password[64];
    BOOL confirmed;
    WCHAR promptText[512];
} PasswordDlgCtx;

// 全局变量
sqlite3 *g_db = NULL;
HWND g_hList, g_hEdit, g_hSearch, g_hTagFilter, g_hTagEdit;
HWND g_hSearchButton;
HWND g_hStatusBar;
static int g_statusBarHeight = 0;   /* 状态栏按字体自适应后的实际高度，供布局对齐 */
int g_currentNoteId = -1;
HWND g_hMainWnd = NULL; 
WCHAR g_currentNoteTitle[256] = {0};
HACCEL g_hAccel = NULL;
#define SEARCH_KEYWORD_MAX 256
WCHAR g_lastSearchKeyword[256] = {0};

HWND g_hSearchLabel, g_hTagEditLabel, g_hTagFilterLabel;
HWND g_hDbSelectLabel, g_hDbSelect;

int g_searchMode = 0;
int g_savedSelectedNoteId = -1;
int g_savedTopIndex = 0;

typedef struct {
    int id;
    WCHAR display[512];
} NoteListItem;
NoteListItem *g_noteItems = NULL;
int g_noteItemCount = 0;
int g_noteItemCapacity = 0;
BOOL g_fts5Available = FALSE;
BOOL g_suppressListNotify = FALSE;

// 表格功能全局状态
int g_tableRows = 3;
int g_tableCols = 3;
int g_tableTotalWidth = DEFAULT_TABLE_TOTAL_WIDTH; // 600像素 * 15 (twips/px)
int g_tableColWidths[MAX_TABLE_COLUMNS] = {0}; // 0表示默认宽度(3000 twips)
BOOL g_tableInputConfirmed = FALSE;

HFONT g_hFontMain = NULL;
HFONT g_hFontEdit = NULL;

// 高分屏(DPI)感知后的等比缩放辅助：界面按 96DPI 设计，运行期按 系统DPI/96 放大固定像素。
// g_sysDpi 在 WinMain 早期通过 GetDeviceCaps 初始化（Win7 安全，无需 Win10 API）。
static int g_sysDpi = 96;
static int DPIS(int v) { return MulDiv(v, g_sysDpi, 96); }

HWND g_hCaseButton;
HANDLE *g_hBackfillThreads = NULL;
size_t g_backfillThreadCount = 0;
size_t g_backfillThreadCapacity = 0;
HANDLE g_hBackfillStopEvent = NULL;
/* 回填停止事件按"代"失效：切库/退出时递增当前代并 signal 旧事件，
   旧线程即使超时未及时退出也不会再复用同一事件（否则新库回填会立即退出）。 */
volatile LONG g_backfillGeneration = 0;
volatile LONG g_backfillEventGeneration = 0;
BOOL g_backfillShutdownTimedOut = FALSE;
/* 数据库代际：每次成功切库递增。投递给主窗口的延迟消息（如内部链接跳转）
   携带发出时的代际，处理时校验，防止切库后用旧库 noteId 加载新库同 ID 笔记。 */
volatile LONG g_dbGeneration = 0;

BOOL g_noteDirty = FALSE;
BOOL g_dbCompatMode = FALSE;  // WAL 启用失败降级 DELETE 时置 TRUE（标题加[兼容模式]）
/* 串台防线：编辑区当前内容绑定的笔记 id。LoadNoteContent 替换内容前解绑、
   成功后绑定；SaveCurrentNote 写库前校验，不一致一律跳过保存。 */
int g_editBoundNoteId = -1;
BOOL g_loadingNote = FALSE;
static UINT_PTR g_searchDebounceTimerId = 0;
static UINT_PTR g_nextSearchDebounceTimerId = IDT_SEARCH_DEBOUNCE_BASE;

WCHAR g_newDbAlias[128] = {0};
BOOL g_newDbAliasConfirmed = FALSE;

WCHAR g_currentDbPath[MAX_PATH * 2] = {0};
WCHAR g_databasesDir[MAX_PATH * 2] = {0};

// 函数声明
LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
LRESULT CALLBACK EditSubclassProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
LRESULT CALLBACK SearchSubclassProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
LRESULT CALLBACK TagFilterSubclassProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
LRESULT CALLBACK ListSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
static DWORD CALLBACK EditStreamInCallback(DWORD_PTR dwCookie, LPBYTE pbBuff, LONG cb, LONG *pcb);
static DWORD CALLBACK EditStreamOutCallback(DWORD_PTR dwCookie, LPBYTE pbBuff, LONG cb, LONG *pcb);
static BOOL IsBackfillStopRequested(void);
static void DeleteNoteInternal(int noteId, BOOL askConfirm);
BOOL GetNoteDisplayText(int noteId, WCHAR *display, int displaySize);
BOOL UpdateNoteInList(int noteId);
BOOL g_bSilentMode = FALSE; 
void EnsureAtLeastOneNote(void); 
void ApplyBulletList(HWND hEdit);
void InsertTodoItem(HWND hEdit);
static int GetTextRangeSafe(HWND hEdit, long start, int len, WCHAR *buf);
static WCHAR GetCharAtPos(HWND hEdit, int pos);
static BOOL IsTodoLinePrefix(HWND hEdit, long lineStart, WCHAR *outBox);
static void ToggleTodoCheckbox(HWND hEdit, int charPos);
static BOOL HandleTodoEnter(HWND hEdit);
void EnsureTables(sqlite3 *db);
BOOL OpenOrCreateDatabase(const WCHAR *dbPath);
void SwitchDatabaseDialog(HWND hwnd, BOOL isNew);
void InitDatabase(void);
void RefreshNoteList(const WCHAR *keyword, const WCHAR *tagFilter);
void LoadNoteContent(int noteId);
BOOL SaveCurrentNote(void);
void NewNote(void);
void DeleteNote(void);
void DeleteNoteById(int noteId);
void InsertFile(void);
void SaveFileAsFromLine(const WCHAR *line);
void UpdateTagFilterCombo(void);
void ShowAboutDialog(HWND hwnd);
void ShowHelpTips(HWND hwnd);
void UTF8ToWide(const char *utf8, WCHAR *wide, int wideSize);
char* WideToUTF8(const WCHAR *wide);
void CenterWindow(HWND hwnd);
void MarkNote(int noteId);
void UpdateStatusBar(const WCHAR *message);
void UpdateNoteTotalCountCache(void);
void HighlightSearchText(void);
void FindNextMatch(void);
void FindPrevMatch(void);
void ToggleReadOnly(int noteId);
void ExportToXML(HWND hwnd);
void ImportFromXML(HWND hwnd);
void ShowMessage(HWND hwnd, const WCHAR *msg, const WCHAR *title, UINT type);
void CleanBlankNotes(void);
BOOL GenerateDbFilename(WCHAR *filename, int maxLen);
void WriteDatabaseAlias(const WCHAR *dbPath, const WCHAR *alias);
BOOL ReadDatabaseAlias(const WCHAR *dbPath, WCHAR *alias, int aliasLen);
void UpdateDbSelectCombo(void);
BOOL VerifyPassword(int noteId, const WCHAR *password);
BOOL SetNotePassword(int noteId, const WCHAR *password);
void EncryptNote(int noteId);
BOOL PromptPassword(HWND hwnd, WCHAR *password, int maxLen, const WCHAR *title, BOOL isNewPassword, const WCHAR *errorMsg);
LRESULT CALLBACK PasswordWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
BOOL IsNoteReadOnly(int noteId);
BOOL IsNoteDeletable(int noteId); 
void UpdateWordCount(void);
char* ConvertPlainToRtf(const char *plainText);
char* RtfToPlainTextUTF8(const char *rtf);
void BackfillPlainTextIndex(sqlite3 *db);
BOOL ClipboardHasOversizedImage(HWND hwnd, DWORD *sizeOut);
BOOL RtfContainsOversizedImage(const char *rtf, size_t limitBytes, size_t *foundBytes);
void UpdateSaveStateStatus(void);
void MarkCurrentNoteDirty(void);
void TriggerSearchFromSearchBox(BOOL keepFocus);
void RestoreSearchBoxFocus(BOOL keepFocus, DWORD selStart, DWORD selEnd);
int CollectMatchesInCurrentNote(int *positions, int maxCount);
void SelectMatchByIndex(int *positions, int count, int index);
BOOL EnsureCurrentNoteSaved(HWND hwnd);

// ==================== 加密功能实现 ====================
#define PWD_SALT_LEN     16
#define PWD_HASH_LEN     32
#define PWD_MAGIC_LEN    1
#define PWD_ITER_LEGACY  100000ULL
#define PWD_ITER_NEW     200000ULL
#define PWD_MAGIC_OLD    ((BYTE)0x01)
#define PWD_MAGIC_NEW    ((BYTE)0x02)
#define PWD_BLOB_LEN     (PWD_MAGIC_LEN + PWD_SALT_LEN + PWD_HASH_LEN)

#define PWD_ITER_DEFAULT PWD_ITER_NEW
#define PWD_MAGIC_DEFAULT PWD_MAGIC_NEW
#define PWD_PBKDF2_ITER PWD_ITER_DEFAULT

// V2 派生：一次 PBKDF2 输出 96 字节并按用途切片，密钥不再完整入库
// [0..31]=AES 内容密钥  [32..63]=HMAC 密钥  [64..95]=校验子（仅此段入库）
#define PWD_MAGIC_V2     ((BYTE)0x03)
#define PWD_DERIVE_V2_LEN 96

static BOOL GenerateRandomSalt(BYTE *saltOut, DWORD len) {
    return BCRYPT_SUCCESS(BCryptGenRandom(NULL, saltOut, len,
                                          BCRYPT_USE_SYSTEM_PREFERRED_RNG));
}

static BOOL Pbkdf2Sha256(const BYTE *pwd, DWORD pwdLen,
                         const BYTE *salt, DWORD saltLen,
                         ULONGLONG iterations, BYTE *out, DWORD outLen) {
    BCRYPT_ALG_HANDLE hAlg = NULL;
    NTSTATUS status = BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM,
                                                  NULL, BCRYPT_ALG_HANDLE_HMAC_FLAG);
    if (!BCRYPT_SUCCESS(status)) return FALSE;

    status = BCryptDeriveKeyPBKDF2(hAlg,
                                   (PUCHAR)pwd, pwdLen,
                                   (PUCHAR)salt, saltLen,
                                   iterations,
                                   out, outLen, 0);
    BCryptCloseAlgorithmProvider(hAlg, 0);
    return BCRYPT_SUCCESS(status);
}

static BOOL HmacSha256(const BYTE *key, DWORD keyLen,
                       const BYTE *data, DWORD dataLen, BYTE *out32) {
    BCRYPT_ALG_HANDLE hAlg = NULL;
    BCRYPT_HASH_HANDLE hHash = NULL;
    NTSTATUS status = BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM,
                                                  NULL, BCRYPT_ALG_HANDLE_HMAC_FLAG);
    if (!BCRYPT_SUCCESS(status)) return FALSE;

    status = BCryptCreateHash(hAlg, &hHash, NULL, 0, (PUCHAR)key, keyLen, 0);
    if (!BCRYPT_SUCCESS(status)) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return FALSE;
    }
    status = BCryptHashData(hHash, (PUCHAR)data, dataLen, 0);
    if (BCRYPT_SUCCESS(status)) {
        status = BCryptFinishHash(hHash, out32, 32, 0);
    }
    BCryptDestroyHash(hHash);
    BCryptCloseAlgorithmProvider(hAlg, 0);
    return BCRYPT_SUCCESS(status);
}

static BOOL DeriveKeysV2(const WCHAR *password, const BYTE *salt16,
                         ULONGLONG iterations, BYTE *out96) {
    static const BYTE v2Label[] = { 'A','L','A','N','O','T','E','-','V','2' };
    BYTE salt2[PWD_SALT_LEN + sizeof(v2Label)];
    memcpy(salt2, salt16, PWD_SALT_LEN);
    memcpy(salt2 + PWD_SALT_LEN, v2Label, sizeof(v2Label));

    int pwdLen = WideCharToMultiByte(CP_UTF8, 0, password, -1, NULL, 0, NULL, NULL);
    if (pwdLen <= 1) return FALSE;
    BYTE *pwdBytes = (BYTE*)malloc(pwdLen);
    if (!pwdBytes) return FALSE;
    if (WideCharToMultiByte(CP_UTF8, 0, password, -1,
                            (char*)pwdBytes, pwdLen, NULL, NULL) <= 0) {
        free(pwdBytes);
        return FALSE;
    }
    BOOL ok = Pbkdf2Sha256(pwdBytes, pwdLen - 1, salt2, sizeof(salt2),
                           iterations, out96, PWD_DERIVE_V2_LEN);
    SecureZeroMemory(pwdBytes, pwdLen);
    free(pwdBytes);
    return ok;
}

static BOOL VerifyPasswordBlob(const WCHAR *password, const BYTE *storedBlob, int blobSize) {
    if (!password || !*password || !storedBlob) return FALSE;

    int pwdLen = WideCharToMultiByte(CP_UTF8, 0, password, -1, NULL, 0, NULL, NULL);
    if (pwdLen <= 1) return FALSE;

    BYTE *pwdBytes = (BYTE*)malloc(pwdLen);
    if (!pwdBytes) return FALSE;
    if (WideCharToMultiByte(CP_UTF8, 0, password, -1, (char*)pwdBytes, pwdLen, NULL, NULL) <= 0) {
        free(pwdBytes);
        return FALSE;
    }

    BOOL ok = FALSE;

    if (blobSize == PWD_BLOB_LEN) {
        BYTE magic = storedBlob[0];
        ULONGLONG iter = 0;

        if (magic == PWD_MAGIC_V2) {
            BYTE keys96[PWD_DERIVE_V2_LEN];
            if (DeriveKeysV2(password, storedBlob + PWD_MAGIC_LEN,
                             PWD_PBKDF2_ITER, keys96)) {
                BYTE diff = 0;
                for (int i = 0; i < PWD_HASH_LEN; i++) {
                    diff |= (keys96[64 + i] ^ storedBlob[PWD_MAGIC_LEN + PWD_SALT_LEN + i]);
                }
                ok = (diff == 0);
            }
            SecureZeroMemory(keys96, sizeof(keys96));
        } else if (magic == PWD_MAGIC_OLD || magic == PWD_MAGIC_NEW) {
            iter = (magic == PWD_MAGIC_OLD) ? PWD_ITER_LEGACY : PWD_ITER_NEW;
            BYTE derived[PWD_HASH_LEN];
            if (Pbkdf2Sha256(pwdBytes, pwdLen - 1,
                             storedBlob + PWD_MAGIC_LEN, PWD_SALT_LEN,
                             iter,
                             derived, PWD_HASH_LEN)) {
                BYTE diff = 0;
                for (int i = 0; i < PWD_HASH_LEN; i++) {
                    diff |= (derived[i] ^ storedBlob[PWD_MAGIC_LEN + PWD_SALT_LEN + i]);
                }
                ok = (diff == 0);
            }
            /* 旧格式分支的派生密钥同样必须清栈（V2 分支已清） */
            SecureZeroMemory(derived, sizeof(derived));
        }
    }

    SecureZeroMemory(pwdBytes, pwdLen);
    free(pwdBytes);
    return ok;
}

BOOL VerifyPassword(int noteId, const WCHAR *password) {
    const char *sql = "SELECT password_hash FROM notes WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    BOOL result = FALSE;

    if (sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL) != SQLITE_OK)
        return FALSE;
    sqlite3_bind_int(stmt, 1, noteId);
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const void *blob = sqlite3_column_blob(stmt, 0);
        int blobSize = sqlite3_column_bytes(stmt, 0);
        if (blob && blobSize > 0) {
            result = VerifyPasswordBlob(password, (const BYTE*)blob, blobSize);
        }
    }
    sqlite3_finalize(stmt);
    return result;
}

static BOOL LoadNotePasswordBlob(int noteId, BYTE *salt, ULONGLONG *iter, BYTE *magicOut) {
    sqlite3_stmt *stmt = NULL;
    BOOL gotSalt = FALSE;
    if (magicOut) *magicOut = 0;
    if (sqlite3_prepare_v2(g_db, "SELECT password_hash FROM notes WHERE id = ?;",
                           -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, noteId);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            const void *blob = sqlite3_column_blob(stmt, 0);
            int blobSize = sqlite3_column_bytes(stmt, 0);
            if (blob && blobSize == PWD_BLOB_LEN) {
                BYTE magic = ((const BYTE*)blob)[0];
                if (magic == PWD_MAGIC_OLD || magic == PWD_MAGIC_NEW ||
                    magic == PWD_MAGIC_V2) {
                    memcpy(salt, (const BYTE*)blob + PWD_MAGIC_LEN, PWD_SALT_LEN);
                    if (magic == PWD_MAGIC_OLD) {
                        *iter = PWD_ITER_LEGACY;
                    } else if (magic == PWD_MAGIC_V2) {
                        *iter = PWD_PBKDF2_ITER;
                    } else {
                        *iter = PWD_ITER_NEW;
                    }
                    if (magicOut) *magicOut = magic;
                    gotSalt = TRUE;
                }
            }
        }
        sqlite3_finalize(stmt);
    }
    return gotSalt;
}

BOOL SetNotePassword(int noteId, const WCHAR *password) {
    if (!password || !*password) return FALSE;

    int pwdLen = WideCharToMultiByte(CP_UTF8, 0, password, -1, NULL, 0, NULL, NULL);
    if (pwdLen <= 1) return FALSE;

    BYTE *pwdBytes = (BYTE*)malloc(pwdLen);
    if (!pwdBytes) return FALSE;
    if (WideCharToMultiByte(CP_UTF8, 0, password, -1, (char*)pwdBytes, pwdLen, NULL, NULL) <= 0) {
        free(pwdBytes);
        return FALSE;
    }

    BYTE salt[PWD_SALT_LEN];
    if (!GenerateRandomSalt(salt, PWD_SALT_LEN)) {
        SecureZeroMemory(pwdBytes, pwdLen);
        free(pwdBytes);
        return FALSE;
    }

    BYTE keys96[PWD_DERIVE_V2_LEN];
    if (!DeriveKeysV2(password, salt, PWD_PBKDF2_ITER, keys96)) {
        SecureZeroMemory(keys96, sizeof(keys96));
        SecureZeroMemory(pwdBytes, pwdLen);
        SecureZeroMemory(salt, sizeof(salt));
        free(pwdBytes);
        return FALSE;
    }

    BYTE blob[PWD_BLOB_LEN];
    blob[0] = PWD_MAGIC_V2;
    memcpy(blob + PWD_MAGIC_LEN, salt, PWD_SALT_LEN);
    memcpy(blob + PWD_MAGIC_LEN + PWD_SALT_LEN, keys96 + 64, PWD_HASH_LEN);

    const char *sql = "UPDATE notes SET password_hash = ? WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    BOOL wrote = FALSE;
    if (sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_blob(stmt, 1, blob, PWD_BLOB_LEN, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 2, noteId);
        /* 写库失败必须如实上报：否则用户以为已加密，实际密码哈希根本没落库 */
        wrote = (sqlite3_step(stmt) == SQLITE_DONE);
        sqlite3_finalize(stmt);
    }

    SecureZeroMemory(pwdBytes, pwdLen);
    SecureZeroMemory(keys96, sizeof(keys96));
    SecureZeroMemory(salt, sizeof(salt));
    SecureZeroMemory(blob, sizeof(blob));
    free(pwdBytes);
    return wrote;
}

// ==================== 确保当前笔记已保存 ====================
BOOL EnsureCurrentNoteSaved(HWND hwnd) {
    if (g_currentNoteId == -1) return TRUE;
    if (!g_noteDirty) return TRUE;
    
    const char *checkSql = "SELECT read_only FROM notes WHERE id = ?;";
    sqlite3_stmt *checkStmt = NULL;
    int isReadOnly = 0;
    
    if (sqlite3_prepare_v2(g_db, checkSql, -1, &checkStmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int(checkStmt, 1, g_currentNoteId);
        if (sqlite3_step(checkStmt) == SQLITE_ROW) {
            isReadOnly = sqlite3_column_int(checkStmt, 0);
        }
        sqlite3_finalize(checkStmt);
    }
    
    if (isReadOnly) {
        // 只读编辑器不可能存在用户输入的真实修改，脏标记只可能来自
        // 程序路径误置；直接清除，避免切换/新建/删除等操作被永久阻断
        g_noteDirty = FALSE;
        UpdateSaveStateStatus();
        return TRUE;
    }
    
    if (!SaveCurrentNote()) {
        /* 串台拦截时 SaveCurrentNote 已弹出明确说明，避免连续弹两个对话框 */
        if (hwnd && (g_currentNoteId == -1 || g_currentNoteId == g_editBoundNoteId)) {
            MessageBoxW(hwnd, L"当前笔记保存失败，操作已取消。", L"保存失败", MB_ICONWARNING);
        }
        return FALSE;
    }
    return TRUE;
}

// ==================== 密码对话框 ====================
LRESULT CALLBACK PasswordWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    #define ID_PW_EDIT 1001
    PasswordDlgCtx *ctx = (PasswordDlgCtx*)GetWindowLongPtr(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCT *pCreate = (CREATESTRUCT*)lParam;
            ctx = (PasswordDlgCtx*)pCreate->lpCreateParams;
            SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)ctx);

            HICON hAppIcon = LoadIconW(GetModuleHandle(NULL), MAKEINTRESOURCEW(100));
            if (hAppIcon) {
                SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hAppIcon);
                SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hAppIcon);
            }

            HWND hPrompt = CreateWindowW(L"STATIC", ctx->promptText,
                         WS_CHILD | WS_VISIBLE | SS_CENTER,
                         DPIS(10), DPIS(10), DPIS(280), DPIS(50), hwnd, NULL, GetModuleHandle(NULL), NULL);

            CreateWindowW(L"EDIT", L"",
                                 WS_CHILD | WS_VISIBLE | WS_BORDER | ES_PASSWORD,
                                 DPIS(10), DPIS(65), DPIS(280), DPIS(25),
                                 hwnd, (HMENU)ID_PW_EDIT, GetModuleHandle(NULL), NULL);
            HWND hEdit = GetDlgItem(hwnd, ID_PW_EDIT);
            SendMessage(hEdit, EM_SETPASSWORDCHAR, (WPARAM)L'*', 0);

            HWND hOkBtn = CreateWindowW(L"BUTTON", L"确定",
                         WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                         DPIS(70), DPIS(105), DPIS(80), DPIS(30),
                         hwnd, (HMENU)IDOK, GetModuleHandle(NULL), NULL);

            HWND hCancelBtn = CreateWindowW(L"BUTTON", L"取消",
                         WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                         DPIS(160), DPIS(105), DPIS(80), DPIS(30),
                         hwnd, (HMENU)IDCANCEL, GetModuleHandle(NULL), NULL);

            if (g_hFontMain) {
                SendMessage(hPrompt, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessage(hEdit, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessage(hOkBtn, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessage(hCancelBtn, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
            }

            SetFocus(hEdit);
            return 0;
        }

        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == IDOK) {
                HWND hEdit = GetDlgItem(hwnd, ID_PW_EDIT);
                WCHAR pwd[64] = {0};
                GetWindowTextW(hEdit, pwd, 64);
                if (wcslen(pwd) < 4) {
                    MessageBoxW(hwnd, L"密码至少需要4位！", L"提示", MB_OK | MB_ICONWARNING);
                    SetFocus(hEdit);
                    SendMessage(hEdit, EM_SETSEL, 0, -1);
                    return 0;
                }
                wcscpy(ctx->password, pwd);
                ctx->confirmed = TRUE;
                /* 对话框销毁前清掉栈上的明文副本 */
                SecureZeroMemory(pwd, sizeof(pwd));
                DestroyWindow(hwnd);
                return 0;
            } else if (id == IDCANCEL) {
                ctx->confirmed = FALSE;
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }

        case WM_CLOSE:
            ctx->confirmed = FALSE;
            DestroyWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);

    #undef ID_PW_EDIT
}

BOOL PromptPassword(HWND hwnd, WCHAR *password, int maxLen, const WCHAR *title, BOOL isNewPassword, const WCHAR *errorMsg) {
    if (!password || maxLen <= 1) return FALSE;

    HINSTANCE hInst = GetModuleHandle(NULL);

    static BOOL classRegistered = FALSE;
    if (!classRegistered) {
        WNDCLASSEXW wc = {0};
        wc.cbSize = sizeof(WNDCLASSEXW);
        wc.lpfnWndProc = PasswordWndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.lpszClassName = L"SnowLitePasswordDlg";
        if (!RegisterClassExW(&wc)) {
            MessageBoxW(hwnd, L"注册密码对话框类失败", L"错误", MB_OK);
            return FALSE;
        }
        classRegistered = TRUE;
    }

    PasswordDlgCtx *ctx = (PasswordDlgCtx*)calloc(1, sizeof(PasswordDlgCtx));
    if (!ctx) return FALSE;

    if (errorMsg && wcslen(errorMsg) > 0) {
        swprintf_s(ctx->promptText, _countof(ctx->promptText), L"%s\n\n%s", 
                  isNewPassword ? L"请设置密码（至少4位）：" : L"请输入密码：",
                  errorMsg);
    } else {
        wcscpy(ctx->promptText, isNewPassword ? L"请设置密码（至少4位）：" : L"请输入密码：");
    }

    int screenWidth = GetSystemMetrics(SM_CXSCREEN);
    int screenHeight = GetSystemMetrics(SM_CYSCREEN);
    int dlgWidth = DPIS(300);
    int dlgHeight = DPIS(180);
    int x = (screenWidth - dlgWidth) / 2;
    int y = (screenHeight - dlgHeight) / 2;

    ctx->confirmed = FALSE;
    ctx->password[0] = 0;

    HWND hDlg = CreateWindowExW(0, L"SnowLitePasswordDlg", title,
                               WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                               x, y, dlgWidth, dlgHeight,
                               hwnd, NULL, hInst, (LPVOID)ctx);
    if (!hDlg) {
        free(ctx);
        MessageBoxW(hwnd, L"创建密码对话框失败", L"错误", MB_OK);
        return FALSE;
    }

    EnableWindow(hwnd, FALSE);

    BOOL autoSaveWasActive = FALSE;
    if (g_hMainWnd) {
        autoSaveWasActive = (KillTimer(g_hMainWnd, IDT_AUTOSAVE) != 0);
    }

    MSG msg = {0};
    int getMessageResult;
    while ((getMessageResult = GetMessageW(&msg, NULL, 0, 0)) > 0) {
        if (!IsWindow(hDlg)) break;
        if (!IsDialogMessageW(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (getMessageResult <= 0) {
        if (getMessageResult == 0) {
            PostQuitMessage((int)msg.wParam);
        }
        if (IsWindow(hDlg)) {
            DestroyWindow(hDlg);
        }
        if (autoSaveWasActive && g_hMainWnd) {
            SetTimer(g_hMainWnd, IDT_AUTOSAVE, AUTOSAVE_INTERVAL_MS, NULL);
        }
        EnableWindow(hwnd, TRUE);
        SecureZeroMemory(ctx->password, sizeof(ctx->password));
        free(ctx);
        if (getMessageResult == -1) {
            MessageBoxW(hwnd, L"密码对话框消息循环发生错误。",
                        L"错误", MB_ICONERROR);
        }
        return FALSE;
    }

    if (autoSaveWasActive && g_hMainWnd) {
        SetTimer(g_hMainWnd, IDT_AUTOSAVE, AUTOSAVE_INTERVAL_MS, NULL);
    }

    EnableWindow(hwnd, TRUE);
    SetForegroundWindow(hwnd);
    BringWindowToTop(hwnd);

    BOOL result = FALSE;
    if (ctx->confirmed && wcslen(ctx->password) >= 4) {
        wcsncpy(password, ctx->password, maxLen - 1);
        password[maxLen - 1] = 0;
        result = TRUE;
    }

    SecureZeroMemory(ctx->password, sizeof(ctx->password));
    free(ctx);
    return result;
}

// ==================== AES-256-CBC 内容加密辅助函数 ====================

static void BytesToHex(const BYTE *bytes, size_t len, char *hex) {
    static const char hexChars[] = "0123456789abcdef";
    for (size_t i = 0; i < len; i++) {
        hex[i * 2] = hexChars[bytes[i] >> 4];
        hex[i * 2 + 1] = hexChars[bytes[i] & 0x0F];
    }
    hex[len * 2] = 0;
}

static BOOL HexToBytes(const char *hex, BYTE *bytes, size_t maxLen) {
    size_t hexLen = strlen(hex);
    if (hexLen % 2 != 0 || hexLen / 2 > maxLen) return FALSE;
    for (size_t i = 0; i < hexLen / 2; i++) {
        int hi, lo;
        char c = hex[i * 2];
        if      (c >= '0' && c <= '9') hi = c - '0';
        else if (c >= 'a' && c <= 'f') hi = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') hi = c - 'A' + 10;
        else return FALSE;
        c = hex[i * 2 + 1];
        if      (c >= '0' && c <= '9') lo = c - '0';
        else if (c >= 'a' && c <= 'f') lo = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') lo = c - 'A' + 10;
        else return FALSE;
        bytes[i] = (BYTE)((hi << 4) | lo);
    }
    return TRUE;
}

static BOOL DeriveKeyFromPassword(const WCHAR *password,
                                   const BYTE *salt, DWORD saltLen,
                                   ULONGLONG iterations,
                                   BYTE *outKey, DWORD keyLen) {
    int pwdLen = WideCharToMultiByte(CP_UTF8, 0, password, -1, NULL, 0, NULL, NULL);
    if (pwdLen <= 1) return FALSE;
    BYTE *pwdBytes = (BYTE*)malloc(pwdLen);
    if (!pwdBytes) return FALSE;
    if (WideCharToMultiByte(CP_UTF8, 0, password, -1,
                            (char*)pwdBytes, pwdLen, NULL, NULL) <= 0) {
        free(pwdBytes);
        return FALSE;
    }
    BOOL ok = Pbkdf2Sha256(pwdBytes, pwdLen - 1, salt, saltLen,
                           iterations, outKey, keyLen);
    SecureZeroMemory(pwdBytes, pwdLen);
    free(pwdBytes);
    return ok;
}

// ENC2 = hex( iv(16) || ciphertext || hmac_sha256(iv||ciphertext) )，带篡改校验
static char* EncryptNoteContent(const BYTE *aesKey32, const BYTE *macKey32,
                                const char *plainContent) {
    if (!plainContent || !macKey32) return NULL;

    size_t plainLen = strlen(plainContent);
    if (plainLen > 0x7FFFFFFFu) return NULL;  /* BCrypt 输入长度按 DWORD 计 */

    BYTE iv[16];
    if (!GenerateRandomSalt(iv, 16)) return NULL;

    BCRYPT_ALG_HANDLE hAlg = NULL;
    BCRYPT_KEY_HANDLE hKey = NULL;
    char *result = NULL;
    BYTE ivCopy[16];

    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_AES_ALGORITHM, NULL, 0) != 0)
        goto enc_done;
    if (BCryptSetProperty(hAlg, BCRYPT_CHAINING_MODE,
                          (PUCHAR)BCRYPT_CHAIN_MODE_CBC,
                          sizeof(BCRYPT_CHAIN_MODE_CBC), 0) != 0)
        goto enc_done;
    if (BCryptGenerateSymmetricKey(hAlg, &hKey, NULL, 0,
                                    (PUCHAR)aesKey32, 32, 0) != 0)
        goto enc_done;

    DWORD cipherLen = 0;
    memcpy(ivCopy, iv, 16);
    if (BCryptEncrypt(hKey, (PUCHAR)plainContent, (ULONG)plainLen, NULL,
                      ivCopy, 16, NULL, 0, &cipherLen, BCRYPT_BLOCK_PADDING) != 0)
        goto enc_done;

    BYTE *cipher = (BYTE*)malloc(cipherLen);
    if (!cipher) goto enc_done;

    memcpy(ivCopy, iv, 16);
    if (BCryptEncrypt(hKey, (PUCHAR)plainContent, (ULONG)plainLen, NULL,
                      ivCopy, 16, cipher, cipherLen, &cipherLen,
                      BCRYPT_BLOCK_PADDING) != 0) {
        free(cipher);
        goto enc_done;
    }

    {
        /* 用 size_t 计算并在 32 位 HMAC 入参/十六进制分配前校验，
           防止超大笔记加密时 DWORD 回绕导致缓冲区过小、写入溢出。 */
        size_t bodyLen = (size_t)16 + (size_t)cipherLen;
        if (bodyLen > 0xFFFFFFFFu || bodyLen > SIZE_MAX - 32) {
            SecureZeroMemory(cipher, cipherLen);
            free(cipher);
            goto enc_done;
        }
        size_t totalBin = bodyLen + 32;
        if (totalBin > (SIZE_MAX - 6) / 2) {
            SecureZeroMemory(cipher, cipherLen);
            free(cipher);
            goto enc_done;
        }
        char *hexStr = (char*)malloc(totalBin * 2 + 6);
        if (hexStr) {
            BYTE *totalBinBuf = (BYTE*)malloc(totalBin);
            if (totalBinBuf) {
                memcpy(totalBinBuf, iv, 16);
                memcpy(totalBinBuf + 16, cipher, cipherLen);
                if (HmacSha256(macKey32, 32, totalBinBuf, bodyLen,
                               totalBinBuf + bodyLen)) {
                    strcpy(hexStr, "ENC2:");
                    BytesToHex(totalBinBuf, totalBin, hexStr + 5);
                    result = hexStr;
                } else {
                    free(hexStr);
                }
                SecureZeroMemory(totalBinBuf, totalBin);
                free(totalBinBuf);
            } else {
                free(hexStr);
            }
        }
    }
    SecureZeroMemory(cipher, cipherLen);
    free(cipher);

enc_done:
    SecureZeroMemory(iv, sizeof(iv));
    SecureZeroMemory(ivCopy, sizeof(ivCopy));
    if (hKey) BCryptDestroyKey(hKey);
    if (hAlg) BCryptCloseAlgorithmProvider(hAlg, 0);
    return result;
}

// ENC2 带 HMAC 校验；ENC1 为旧格式仅校验 padding，macKey32 传 NULL
static char* DecryptNoteContent(const BYTE *aesKey32, const BYTE *macKey32,
                                const char *encContent) {
    if (!encContent) return NULL;

    BOOL isV2 = FALSE;
    if (strncmp(encContent, "ENC2:", 5) == 0) {
        isV2 = TRUE;
    } else if (strncmp(encContent, "ENC1:", 5) != 0) {
        return NULL;
    }

    const char *hexData = encContent + 5;
    DWORD hexLen = (DWORD)strlen(hexData);
    if (hexLen < 64) return NULL;

    DWORD binLen = hexLen / 2;
    BYTE *binData = (BYTE*)malloc(binLen);
    if (!binData) return NULL;
    if (!HexToBytes(hexData, binData, binLen)) {
        free(binData);
        return NULL;
    }

    if (isV2) {
        if (binLen < 16 + 16 + 32 || !macKey32) {
            free(binData);
            return NULL;
        }
        DWORD bodyLen = binLen - 32;
        BYTE calcMac[32];
        BOOL macOk = HmacSha256(macKey32, 32, binData, bodyLen, calcMac);
        if (macOk) {
            BYTE diff = 0;
            for (int i = 0; i < 32; i++) {
                diff |= (BYTE)(calcMac[i] ^ binData[bodyLen + i]);
            }
            macOk = (diff == 0);
        }
        SecureZeroMemory(calcMac, sizeof(calcMac));
        if (!macOk) {
            free(binData);
            return NULL;
        }
    }

    BYTE *iv = binData;
    BYTE *cipher = binData + 16;
    DWORD cipherLen = binLen - 16 - (isV2 ? 32 : 0);

    BCRYPT_ALG_HANDLE hAlg = NULL;
    BCRYPT_KEY_HANDLE hKey = NULL;
    char *result = NULL;
    BYTE ivCopy[16];

    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_AES_ALGORITHM, NULL, 0) != 0)
        goto dec_done;
    if (BCryptSetProperty(hAlg, BCRYPT_CHAINING_MODE,
                          (PUCHAR)BCRYPT_CHAIN_MODE_CBC,
                          sizeof(BCRYPT_CHAIN_MODE_CBC), 0) != 0)
        goto dec_done;
    if (BCryptGenerateSymmetricKey(hAlg, &hKey, NULL, 0,
                                    (PUCHAR)aesKey32, 32, 0) != 0)
        goto dec_done;

    DWORD plainLen = 0;
    memcpy(ivCopy, iv, 16);
    if (BCryptDecrypt(hKey, cipher, cipherLen, NULL,
                      ivCopy, 16, NULL, 0, &plainLen, BCRYPT_BLOCK_PADDING) != 0)
        goto dec_done;

    BYTE *plain = (BYTE*)malloc(plainLen + 1);
    if (!plain) goto dec_done;

    memcpy(ivCopy, iv, 16);
    if (BCryptDecrypt(hKey, cipher, cipherLen, NULL,
                      ivCopy, 16, plain, plainLen, &plainLen,
                      BCRYPT_BLOCK_PADDING) == 0) {
        plain[plainLen] = 0;
        result = (char*)plain;
    } else {
        SecureZeroMemory(plain, plainLen);
        free(plain);
    }

dec_done:
    if (hKey) BCryptDestroyKey(hKey);
    if (hAlg) BCryptCloseAlgorithmProvider(hAlg, 0);
    SecureZeroMemory(binData, binLen);
    free(binData);
    return result;
}

void EncryptNote(int noteId) {
    if (!EnsureCurrentNoteSaved(g_hMainWnd)) return;

    const char *sql = "SELECT encrypted, read_only FROM notes WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    int isEncrypted = 0;
    int isReadOnly = 0;
    BOOL stateLoaded = FALSE;

    if (sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, noteId);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            isEncrypted = sqlite3_column_int(stmt, 0);
            isReadOnly = sqlite3_column_int(stmt, 1);
            stateLoaded = TRUE;
        }
        sqlite3_finalize(stmt);
    }

    if (!stateLoaded) {
        MessageBoxW(g_hMainWnd, L"无法读取笔记状态。",
                    L"数据库错误", MB_ICONERROR);
        UpdateStatusBar(L"操作失败：无法读取笔记状态");
        return;
    }

    if (isReadOnly && !isEncrypted) {
        MessageBoxW(g_hMainWnd, L"该笔记为只读状态，无法加密。",
                    L"提示", MB_ICONINFORMATION);
        UpdateStatusBar(L"加密失败：笔记为只读");
        return;
    }

    if (isEncrypted) {
        WCHAR password[64] = {0};
        const WCHAR *errorMsg = NULL;
        BOOL success = FALSE;
        
        while (1) {
            if (!PromptPassword(GetActiveWindow(), password, 64, L"解密笔记 - 请输入密码", FALSE, errorMsg)) {
                SecureZeroMemory(password, sizeof(password));
                return;
            }
            if (VerifyPassword(noteId, password)) {
                success = TRUE;
                break;
            } else {
                errorMsg = L"❌ 密码错误，请重新输入！";
                SecureZeroMemory(password, sizeof(password));
            }
        }

        if (success) {
            BYTE salt[PWD_SALT_LEN] = {0};
            ULONGLONG iter = PWD_PBKDF2_ITER;
            BYTE pwdMagic = 0;
            BOOL gotSalt = LoadNotePasswordBlob(noteId, salt, &iter, &pwdMagic);

            char *encContent = NULL;
            sqlite3_stmt *cntStmt = NULL;
            if (sqlite3_prepare_v2(g_db, "SELECT content FROM notes WHERE id = ?;",
                                   -1, &cntStmt, NULL) == SQLITE_OK) {
                sqlite3_bind_int(cntStmt, 1, noteId);
                if (sqlite3_step(cntStmt) == SQLITE_ROW) {
                    const char *cnt = (const char*)sqlite3_column_text(cntStmt, 0);
                    if (cnt) encContent = _strdup(cnt);
                }
                sqlite3_finalize(cntStmt);
            }

            char *plainContent = NULL;
            BOOL decryptError = FALSE;
            BOOL kdfFailed = FALSE;   /* 区分"密钥派生失败"与"密码哈希缺失"，避免误导用户 */

            if (gotSalt && encContent) {
                if (pwdMagic == PWD_MAGIC_V2) {
                    BYTE keys96[PWD_DERIVE_V2_LEN];
                    if (DeriveKeysV2(password, salt, iter, keys96)) {
                        if (strncmp(encContent, "ENC2:", 5) == 0) {
                            plainContent = DecryptNoteContent(keys96, keys96 + 32, encContent);
                            if (!plainContent) {
                                MessageBoxW(g_hMainWnd,
                                    L"解密失败：密文校验未通过，数据可能已损坏或被篡改。",
                                    L"解密错误", MB_ICONERROR);
                                decryptError = TRUE;
                            }
                        } else {
                            MessageBoxW(g_hMainWnd, L"加密格式不识别，数据可能已损坏。",
                                        L"解密错误", MB_ICONERROR);
                            decryptError = TRUE;
                        }
                        SecureZeroMemory(keys96, sizeof(keys96));
                    } else {
                        kdfFailed = TRUE;
                    }
                } else {
                    BYTE aesKey[PWD_HASH_LEN];
                    if (DeriveKeyFromPassword(password, salt, PWD_SALT_LEN, iter,
                                              aesKey, PWD_HASH_LEN)) {
                        if (strncmp(encContent, "ENC1:", 5) == 0) {
                            plainContent = DecryptNoteContent(aesKey, NULL, encContent);
                            if (!plainContent) {
                                MessageBoxW(g_hMainWnd, L"解密失败：笔记密文可能已损坏。",
                                            L"解密错误", MB_ICONERROR);
                                decryptError = TRUE;
                            }
                        } else {
                            MessageBoxW(g_hMainWnd, L"加密格式不识别，数据可能已损坏。",
                                        L"解密错误", MB_ICONERROR);
                            decryptError = TRUE;
                        }
                        SecureZeroMemory(aesKey, sizeof(aesKey));
                    } else {
                        kdfFailed = TRUE;
                    }
                }
            } else if (encContent) {
                if (strncmp(encContent, "ENC1:", 5) == 0 ||
                    strncmp(encContent, "ENC2:", 5) == 0) {
                    MessageBoxW(g_hMainWnd,
                        L"密码哈希格式异常且内容已加密，无法解密。",
                        L"解密错误", MB_ICONERROR);
                    decryptError = TRUE;
                } else {
                    plainContent = _strdup(encContent);
                }
            }

            if (plainContent) {
                char *plainUtf8 = RtfToPlainTextUTF8(plainContent);
                sqlite3_stmt *updStmt = NULL;
                BOOL updateOk = FALSE;
                if (sqlite3_prepare_v2(g_db,
                    "UPDATE notes SET content = ?, plain_text = ?, "
                    "encrypted = 0, password_hash = NULL WHERE id = ?;",
                    -1, &updStmt, NULL) == SQLITE_OK) {
                    sqlite3_bind_text(updStmt, 1, plainContent, -1, SQLITE_TRANSIENT);
                    sqlite3_bind_text(updStmt, 2, plainUtf8 ? plainUtf8 : "", -1, SQLITE_TRANSIENT);
                    sqlite3_bind_int(updStmt, 3, noteId);
                    updateOk = (sqlite3_step(updStmt) == SQLITE_DONE);
                    sqlite3_finalize(updStmt);
                }
                if (plainUtf8) free(plainUtf8);
                SecureZeroMemory(plainContent, strlen(plainContent));
                free(plainContent);
                if (updateOk) {
                    UpdateStatusBar(L"笔记已解密");
                    if (noteId == g_currentNoteId) {
                        LoadNoteContent(noteId);
                        KillTimer(g_hMainWnd, IDT_DECRYPT_REHIGHLIGHT);
                        SetTimer(g_hMainWnd, IDT_DECRYPT_REHIGHLIGHT, 50, NULL);
                    }
                } else {
                    decryptError = TRUE;
                    MessageBoxW(g_hMainWnd,
                        L"解密后的内容无法写入数据库，原密文未修改。",
                        L"解密失败", MB_ICONERROR);
                }
            } else if (!decryptError) {
                MessageBoxW(g_hMainWnd,
                    kdfFailed
                        ? L"密钥派生失败（系统加密组件不可用或内存不足），无法解密此笔记。"
                        : L"无法解密此笔记：未找到有效密码哈希或内容为空。",
                    L"解密失败", MB_ICONERROR);
            }

            if (encContent) {
                SecureZeroMemory(encContent, strlen(encContent));
                free(encContent);
            }
        }
        SecureZeroMemory(password, sizeof(password));
    } else {
        WCHAR password[64] = {0};
        WCHAR confirmPassword[64] = {0};
        const WCHAR *errorMsg = NULL;
        
        while (1) {
            if (!PromptPassword(GetActiveWindow(), password, 64, L"设置笔记加密密码", TRUE, errorMsg)) {
                SecureZeroMemory(password, sizeof(password));
                return;
            }
            if (wcslen(password) < 4) {
                errorMsg = L"❌ 密码至少需要4位，请重新输入！";
                SecureZeroMemory(password, sizeof(password));
                continue;
            }
            if (!PromptPassword(GetActiveWindow(), confirmPassword, 64,
                                L"确认笔记加密密码", TRUE, NULL)) {
                SecureZeroMemory(password, sizeof(password));
                SecureZeroMemory(confirmPassword, sizeof(confirmPassword));
                return;
            }
            if (wcscmp(password, confirmPassword) != 0) {
                errorMsg = L"❌ 两次输入的密码不一致，请重新输入！";
                SecureZeroMemory(password, sizeof(password));
                SecureZeroMemory(confirmPassword, sizeof(confirmPassword));
                continue;
            }
            SecureZeroMemory(confirmPassword, sizeof(confirmPassword));
            break;
        }

        if (!SetNotePassword(noteId, password)) {
            /* 派生密钥或写库失败：必须明说笔记仍是未加密状态，
               否则用户以为已加密而实际没有保护。 */
            MessageBoxW(g_hMainWnd,
                L"无法生成或写入加密密钥（系统加密组件不可用或数据库写入失败）。\n"
                L"笔记保持未加密状态，内容未被修改。",
                L"加密失败", MB_ICONERROR);
            SecureZeroMemory(password, sizeof(password));
            return;
        }

        BYTE salt[PWD_SALT_LEN] = {0};
        ULONGLONG iterUnused = PWD_PBKDF2_ITER;
        BYTE pwdMagicUnused = 0;
        BOOL gotSalt = LoadNotePasswordBlob(noteId, salt, &iterUnused, &pwdMagicUnused);

        char *plainContent = NULL;
        sqlite3_stmt *cntStmt = NULL;
        if (sqlite3_prepare_v2(g_db, "SELECT content FROM notes WHERE id = ?;",
                               -1, &cntStmt, NULL) == SQLITE_OK) {
            sqlite3_bind_int(cntStmt, 1, noteId);
            if (sqlite3_step(cntStmt) == SQLITE_ROW) {
                const char *cnt = (const char*)sqlite3_column_text(cntStmt, 0);
                if (cnt) plainContent = _strdup(cnt);
            }
            sqlite3_finalize(cntStmt);
        }

        char *encContent = NULL;
        if (gotSalt && plainContent) {
            BYTE keys96[PWD_DERIVE_V2_LEN];
            if (DeriveKeysV2(password, salt, PWD_PBKDF2_ITER, keys96)) {
                encContent = EncryptNoteContent(keys96, keys96 + 32, plainContent);
            }
            SecureZeroMemory(keys96, sizeof(keys96));
        }

        sqlite3_stmt *updStmt = NULL;
        if (encContent) {
            BOOL updateOk = FALSE;
            if (sqlite3_prepare_v2(g_db,
                "UPDATE notes SET content = ?, plain_text = NULL, "
                "encrypted = 1 WHERE id = ?;",
                -1, &updStmt, NULL) == SQLITE_OK) {
                sqlite3_bind_text(updStmt, 1, encContent, -1, SQLITE_TRANSIENT);
                sqlite3_bind_int(updStmt, 2, noteId);
                updateOk = (sqlite3_step(updStmt) == SQLITE_DONE);
                sqlite3_finalize(updStmt);
            }
            SecureZeroMemory(encContent, strlen(encContent));
            free(encContent);
            if (updateOk) {
                UpdateStatusBar(L"笔记已设置密码锁定");
                if (noteId == g_currentNoteId) {
                    LoadNoteContent(noteId);
                }
            } else {
                if (sqlite3_prepare_v2(g_db,
                    "UPDATE notes SET password_hash = NULL WHERE id = ?;",
                    -1, &updStmt, NULL) == SQLITE_OK) {
                    sqlite3_bind_int(updStmt, 1, noteId);
                    sqlite3_step(updStmt);
                    sqlite3_finalize(updStmt);
                }
                MessageBoxW(g_hMainWnd,
                    L"无法将加密内容写入数据库，原正文未修改。",
                    L"加密失败", MB_ICONERROR);
                UpdateStatusBar(L"加密失败");
            }
        } else {
            if (sqlite3_prepare_v2(g_db,
                /* 正文未被加密也未被修改，绝不能顺手清掉 plain_text 搜索索引 */
                "UPDATE notes SET password_hash = NULL, encrypted = 0 WHERE id = ?;",
                -1, &updStmt, NULL) == SQLITE_OK) {
                sqlite3_bind_int(updStmt, 1, noteId);
                sqlite3_step(updStmt);
                sqlite3_finalize(updStmt);
            }
            MessageBoxW(g_hMainWnd,
                L"加密失败：无法读取笔记内容，笔记保持未加密状态，内容未被修改。",
                L"加密错误", MB_ICONERROR);
            UpdateStatusBar(L"加密失败");
        }

        if (plainContent) {
            SecureZeroMemory(plainContent, strlen(plainContent));
            free(plainContent);
        }

        SecureZeroMemory(confirmPassword, sizeof(confirmPassword));
        SecureZeroMemory(password, sizeof(password));
    }

    UpdateNoteInList(noteId);
}

// ==================== 只读功能 ====================
void ToggleReadOnly(int noteId) {
    if (!EnsureCurrentNoteSaved(g_hMainWnd)) return;

    const char *selectSql = "SELECT read_only, encrypted FROM notes WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    int current = 0;
    int isEncrypted = 0;
    BOOL stateLoaded = FALSE;
    if (sqlite3_prepare_v2(g_db, selectSql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, noteId);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            current = sqlite3_column_int(stmt, 0);
            isEncrypted = sqlite3_column_int(stmt, 1);
            stateLoaded = TRUE;
        }
        sqlite3_finalize(stmt);
    }
    
    if (!stateLoaded) {
        MessageBoxW(g_hMainWnd, L"无法读取笔记只读状态。",
                    L"数据库错误", MB_ICONERROR);
        return;
    }

    if (current && isEncrypted) {
        MessageBoxW(g_hMainWnd,
                    L"该笔记已加密，必须先解密才能取消只读。",
                    L"提示", MB_ICONINFORMATION);
        UpdateStatusBar(L"无法取消只读：笔记已加密");
        return;
    }

    int newState = current ? 0 : 1;
    const char *updateSql = "UPDATE notes SET read_only = ? WHERE id = ?;";
    BOOL updateOk = FALSE;
    if (sqlite3_prepare_v2(g_db, updateSql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, newState);
        sqlite3_bind_int(stmt, 2, noteId);
        updateOk = (sqlite3_step(stmt) == SQLITE_DONE);
        sqlite3_finalize(stmt);
    }
    if (!updateOk) {
        MessageBoxW(g_hMainWnd, L"无法更新笔记只读状态。",
                    L"数据库错误", MB_ICONERROR);
        return;
    }
    
    UpdateNoteInList(noteId);   
    if (noteId == g_currentNoteId) {
        LoadNoteContent(noteId);
    }  
    UpdateStatusBar(newState ? L"笔记已设为只读" : L"笔记已取消只读");
}

/* ==================== 批量设置 / 取消只读（列表多选右键） ====================
   规则与单条 ToggleReadOnly 保持一致：
     · 取消只读时跳过"已加密"的笔记（必须先解密），并统计跳过条数；
     · 状态本来就一致的笔记不重复写库；
     · 结束后恢复调用方传入的多选状态（LoadNoteContent 可能把选区收成单选）。

   分批提交（BATCH_READONLY_TX_SIZE 条一个事务）：
     整个操作放在一个事务里时，几千条会让写锁持有数秒到数十秒，一旦撞上后台
     plain_text 回填线程（独立连接）的写锁，COMMIT 就可能 BUSY 而整体回滚 ——
     一条都不生效。分批后单个事务很短，失败时也只丢当前这一批，已提交的批次
     如实保留并明确告知用户。

   totalSelected：用户在列表里真实选中的条数。超出单次处理上限时必须如实告知，
   绝不能像旧版那样静默截断（选 2000 条却只改前 512 条，还报"成功"）。 */
#define BATCH_READONLY_MAX_IDS 2048   /* 单次批量操作最多处理的条数 */
#define BATCH_READONLY_TX_SIZE 500    /* 每个事务提交的条数 */

static BOOL RefreshNoteDisplayInList(int noteId);   /* 定义在列表包装函数之后 */
static int  List_FindIndexById(int noteId);
static BOOL GetNoteDisplayTextWithStmt(sqlite3_stmt *stmt, int noteId,
                                       WCHAR *display, int displaySize);

static void SetReadOnlyForNotes(const int *ids, int count, BOOL readOnly,
                                int totalSelected)
{
    sqlite3_stmt *selStmt = NULL;
    sqlite3_stmt *updStmt = NULL;
    int *changedIds = NULL;
    int changedCount = 0;      /* 实际写库生效的条数（与 changedIds 同步） */
    int skippedEncrypted = 0;
    int unchanged = 0;         /* 状态本来就一致、无需写库的条数 */
    int processed = 0;         /* 已成功提交的条数 */
    int failPos = -1;
    BOOL failed = FALSE;

    if (!ids || count <= 0) return;
    if (!EnsureCurrentNoteSaved(g_hMainWnd)) return;
    if (totalSelected < count) totalSelected = count;

    changedIds = (int*)malloc(sizeof(int) * (size_t)count);
    if (!changedIds) {
        MessageBoxW(g_hMainWnd,
            L"批量更新只读状态失败：内存不足，未修改任何笔记。",
            L"错误", MB_ICONERROR);
        UpdateStatusBar(L"批量设置只读失败");
        return;
    }

    if (sqlite3_prepare_v2(g_db, "SELECT read_only, encrypted FROM notes WHERE id = ?;",
                           -1, &selStmt, NULL) != SQLITE_OK) {
        failed = TRUE;
    }
    if (!failed &&
        sqlite3_prepare_v2(g_db, "UPDATE notes SET read_only = ? WHERE id = ?;",
                           -1, &updStmt, NULL) != SQLITE_OK) {
        failed = TRUE;
    }

    for (int start = 0; start < count && !failed; start += BATCH_READONLY_TX_SIZE) {
        int end = start + BATCH_READONLY_TX_SIZE;
        int batchChangedMark = changedCount;
        int batchSkippedMark = skippedEncrypted;
        int batchUnchangedMark = unchanged;
        BOOL batchFailed = FALSE;

        if (end > count) end = count;

        if (sqlite3_exec(g_db, "BEGIN IMMEDIATE;", NULL, NULL, NULL) != SQLITE_OK) {
            /* 事务开不起来（库被占用/锁）就绝不逐条自动提交 */
            failed = TRUE;
            failPos = start;
            break;
        }

        for (int i = start; i < end; i++) {
            int noteId = ids[i];
            int cur = 0;
            int enc = 0;

            sqlite3_reset(selStmt);
            sqlite3_bind_int(selStmt, 1, noteId);
            int selRc = sqlite3_step(selStmt);
            if (selRc == SQLITE_DONE) continue;   /* 笔记已不存在 */
            if (selRc != SQLITE_ROW) {            /* 步进出错不能当成"不存在"静默跳过 */
                batchFailed = TRUE;
                failPos = i;
                break;
            }
            cur = sqlite3_column_int(selStmt, 0);
            enc = sqlite3_column_int(selStmt, 1);

            if (!readOnly && cur && enc) { skippedEncrypted++; continue; }
            if ((cur != 0) == (readOnly != FALSE)) { unchanged++; continue; }

            sqlite3_reset(updStmt);
            sqlite3_bind_int(updStmt, 1, readOnly ? 1 : 0);
            sqlite3_bind_int(updStmt, 2, noteId);
            if (sqlite3_step(updStmt) != SQLITE_DONE) {
                batchFailed = TRUE;
                failPos = i;
                break;
            }
            changedIds[changedCount++] = noteId;
        }

        if (batchFailed ||
            sqlite3_exec(g_db, "COMMIT;", NULL, NULL, NULL) != SQLITE_OK) {
            /* COMMIT 失败（如 SQLITE_BUSY）时事务仍然开着，必须回滚，
               否则后续所有写库都会撞 "cannot start a transaction within a transaction" */
            sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
            changedCount = batchChangedMark;       /* 本批作废：撤销计数 */
            skippedEncrypted = batchSkippedMark;
            unchanged = batchUnchangedMark;
            failed = TRUE;
            if (failPos < 0) failPos = start;
            break;
        }

        processed = end;

        /* 进度：大批量时让状态栏如实反映进度，界面不至于看着像卡死 */
        WCHAR prog[128];
        _snwprintf_s(prog, _countof(prog), _TRUNCATE,
                     L"正在处理 %d / %d 条…", processed, count);
        UpdateStatusBar(prog);
    }

    if (selStmt) sqlite3_finalize(selStmt);
    if (updStmt) sqlite3_finalize(updStmt);

    /* 刷新列表显示：复用一条 prepared 语句取文本，最后只做一次区间重绘，
       避免几千次 prepare + 几千次单条重绘把主线程卡死 */
    if (changedCount > 0) {
        sqlite3_stmt *dispStmt = NULL;
        if (sqlite3_prepare_v2(g_db,
                "SELECT title, marked, encrypted, read_only FROM notes WHERE id = ?;",
                -1, &dispStmt, NULL) == SQLITE_OK) {
            int minIdx = INT_MAX;
            int maxIdx = -1;
            for (int i = 0; i < changedCount; i++) {
                int idx = List_FindIndexById(changedIds[i]);
                WCHAR display[512];
                if (idx < 0) continue;
                if (!GetNoteDisplayTextWithStmt(dispStmt, changedIds[i],
                                                display, _countof(display))) {
                    continue;
                }
                wcsncpy(g_noteItems[idx].display, display, 511);
                g_noteItems[idx].display[511] = 0;
                if (idx < minIdx) minIdx = idx;
                if (idx > maxIdx) maxIdx = idx;
            }
            sqlite3_finalize(dispStmt);
            if (maxIdx >= minIdx) {
                ListView_RedrawItems(g_hList, minIdx, maxIdx);
                /* 列表是 LVS_OWNERDATA 虚拟列表：RedrawItems 在 owner-data 下
                   不保证产生无效区，显式失效一次，确保 UpdateWindow 真的重绘 */
                InvalidateRect(g_hList, NULL, FALSE);
            }
        }
        UpdateWindow(g_hList);
    }
    free(changedIds);
    changedIds = NULL;

    /* 当前笔记若受影响则重新载入以应用只读样式 */
    if (g_currentNoteId > 0) {
        for (int i = 0; i < count; i++) {
            if (ids[i] == g_currentNoteId) {
                LoadNoteContent(g_currentNoteId);
                break;
            }
        }
    }

    /* 恢复多选状态：LoadNoteContent 可能把选区收成单选 */
    g_suppressListNotify = TRUE;
    ListView_SetItemState(g_hList, -1, 0, LVIS_SELECTED);
    for (int i = 0; i < count; i++) {
        int idx = List_FindIndexById(ids[i]);
        if (idx >= 0) {
            ListView_SetItemState(g_hList, idx, LVIS_SELECTED, LVIS_SELECTED);
        }
    }
    g_suppressListNotify = FALSE;

    /* ---- 结果提示：一律如实写出"选中 / 处理 / 生效 / 跳过 / 未处理" ---- */
    {
        WCHAR msg[768];
        WCHAR status[256];
        int unprocessed = totalSelected - processed;

        if (failed) {
            _snwprintf_s(msg, _countof(msg), _TRUNCATE,
                L"批量%ls只读中途失败（数据库可能被其他程序占用）。\n\n"
                L"选中：%d 条\n"
                L"已成功处理：前 %d 条（已生效，未回滚）\n"
                L"失败位置：第 %d 条所在的那一批已整体回滚\n"
                L"未处理：%d 条\n\n"
                L"请关闭占用数据库的程序后，重新选中剩余笔记再试一次。",
                readOnly ? L"设为" : L"取消",
                totalSelected, processed,
                (failPos >= 0 ? failPos + 1 : 1),
                totalSelected - processed);
            MessageBoxW(g_hMainWnd, msg, L"批量操作未完成", MB_ICONWARNING);

            _snwprintf_s(status, _countof(status), _TRUNCATE,
                         L"批量操作中断：前 %d 条已生效，其余未处理",
                         processed);
            UpdateStatusBar(status);
            return;
        }

        _snwprintf_s(msg, _countof(msg), _TRUNCATE,
            L"%ls完成。\n\n"
            L"选中：%d 条\n"
            L"本次处理：%d 条（单次上限 %d 条）\n"
            L"实际生效：%d 条\n"
            L"状态已一致、未改动：%d 条\n"
            L"跳过（已加密，需先解密）：%d 条\n"
            L"未处理：%d 条",
            readOnly ? L"设为只读" : L"取消只读",
            totalSelected, processed, BATCH_READONLY_MAX_IDS,
            changedCount, unchanged, skippedEncrypted, unprocessed);
        if (unprocessed > 0) {
            size_t cur = wcslen(msg);
            _snwprintf_s(msg + cur, _countof(msg) - cur, _TRUNCATE,
                         L"\n\n注意：未处理的 %d 条已解除选中，请按需分批重新选中后再操作。",
                         unprocessed);
        }
        MessageBoxW(g_hMainWnd, msg, L"批量操作完成",
                    unprocessed > 0 ? MB_ICONWARNING : MB_ICONINFORMATION);

        if (unprocessed > 0) {
            _snwprintf_s(status, _countof(status), _TRUNCATE,
                         L"已处理 %d 条（生效 %d 条），另有 %d 条超出单次上限未处理",
                         processed, changedCount, unprocessed);
        } else if (skippedEncrypted > 0) {
            _snwprintf_s(status, _countof(status), _TRUNCATE,
                         L"已处理 %d 条：生效 %d 条，跳过 %d 条已加密笔记（需先解密）",
                         processed, changedCount, skippedEncrypted);
        } else {
            _snwprintf_s(status, _countof(status), _TRUNCATE,
                         L"已处理 %d 条：生效 %d 条", processed, changedCount);
        }
        UpdateStatusBar(status);
    }
}

// ==================== XML 导入导出（修复版） ====================

typedef struct XmlTag {
    const char *start;
    const char *after;
    const char *name;
    size_t nameLen;
    BOOL closing;
    BOOL selfClosing;
} XmlTag;

typedef struct XmlElement {
    const char *openStart;
    const char *contentStart;
    const char *contentEnd;
    const char *afterEnd;
} XmlElement;

typedef struct XmlTextBuffer {
    char *data;
    size_t len;
    size_t cap;
    size_t maxLen;
} XmlTextBuffer;

static const char* FindBoundedText(const char *start, const char *end,
                                   const char *needle, size_t needleLen) {
    if (!start || !end || !needle || end < start || needleLen == 0) return NULL;
    const char *p = start;
    while ((size_t)(end - p) >= needleLen) {
        p = (const char*)memchr(p, needle[0], (size_t)(end - p));
        if (!p || (size_t)(end - p) < needleLen) return NULL;
        if (memcmp(p, needle, needleLen) == 0) return p;
        p++;
    }
    return NULL;
}

static BOOL XmlIsNameStart(char ch) {
    return (ch >= 'A' && ch <= 'Z') ||
           (ch >= 'a' && ch <= 'z') ||
           ch == '_' || ch == ':';
}

static BOOL XmlIsNameChar(char ch) {
    return XmlIsNameStart(ch) ||
           (ch >= '0' && ch <= '9') ||
           ch == '-' || ch == '.';
}

static const char* FindXmlTagEnd(const char *tagStart, const char *end) {
    char quote = 0;
    for (const char *p = tagStart + 1; p < end; p++) {
        if (quote) {
            if (*p == quote) quote = 0;
        } else if (*p == '\'' || *p == '"') {
            quote = *p;
        } else if (*p == '>') {
            return p + 1;
        }
    }
    return NULL;
}

static const char* FindXmlDeclarationEnd(const char *start, const char *end) {
    char quote = 0;
    int bracketDepth = 0;
    for (const char *p = start + 2; p < end; p++) {
        if (quote) {
            if (*p == quote) quote = 0;
            continue;
        }
        if (*p == '\'' || *p == '"') {
            quote = *p;
        } else if (*p == '[') {
            bracketDepth++;
        } else if (*p == ']' && bracketDepth > 0) {
            bracketDepth--;
        } else if (*p == '>' && bracketDepth == 0) {
            return p + 1;
        }
    }
    return NULL;
}

// Returns 1 for a tag, 0 when no more tags exist, and -1 for malformed XML.
static int NextXmlTag(const char *start, const char *end, XmlTag *tag) {
    const char *p = start;
    if (!start || !end || !tag || end < start) return -1;

    while (p < end) {
        const char *lt = (const char*)memchr(p, '<', (size_t)(end - p));
        if (!lt) return 0;

        if ((size_t)(end - lt) >= 4 && memcmp(lt, "<!--", 4) == 0) {
            const char *close = FindBoundedText(lt + 4, end, "-->", 3);
            if (!close) return -1;
            p = close + 3;
            continue;
        }
        if ((size_t)(end - lt) >= 9 && memcmp(lt, "<![CDATA[", 9) == 0) {
            const char *close = FindBoundedText(lt + 9, end, "]]>", 3);
            if (!close) return -1;
            p = close + 3;
            continue;
        }
        if ((size_t)(end - lt) >= 2 && memcmp(lt, "<?", 2) == 0) {
            const char *close = FindBoundedText(lt + 2, end, "?>", 2);
            if (!close) return -1;
            p = close + 2;
            continue;
        }
        if ((size_t)(end - lt) >= 2 && memcmp(lt, "<!", 2) == 0) {
            const char *after = FindXmlDeclarationEnd(lt, end);
            if (!after) return -1;
            p = after;
            continue;
        }

        const char *after = FindXmlTagEnd(lt, end);
        if (!after) return -1;

        const char *name = lt + 1;
        BOOL closing = FALSE;
        if (name < after - 1 && *name == '/') {
            closing = TRUE;
            name++;
        }
        if (name >= after - 1 || !XmlIsNameStart(*name)) return -1;

        const char *nameEnd = name + 1;
        while (nameEnd < after - 1 && XmlIsNameChar(*nameEnd)) nameEnd++;

        const char *tail = after - 2;
        while (tail >= nameEnd &&
               (*tail == ' ' || *tail == '\t' ||
                *tail == '\r' || *tail == '\n')) {
            tail--;
        }

        tag->start = lt;
        tag->after = after;
        tag->name = name;
        tag->nameLen = (size_t)(nameEnd - name);
        tag->closing = closing;
        tag->selfClosing = !closing && tail >= nameEnd && *tail == '/';
        return 1;
    }
    return 0;
}

static BOOL XmlTagNameIs(const XmlTag *tag, const char *name) {
    size_t nameLen = strlen(name);
    return tag && tag->nameLen == nameLen &&
           memcmp(tag->name, name, nameLen) == 0;
}

static BOOL FindXmlElementEnd(const XmlTag *openTag, const char *end,
                              XmlElement *element) {
    if (!openTag || !element || openTag->closing) return FALSE;

    element->openStart = openTag->start;
    element->contentStart = openTag->after;
    if (openTag->selfClosing) {
        element->contentEnd = openTag->after;
        element->afterEnd = openTag->after;
        return TRUE;
    }

    int depth = 1;
    const char *cursor = openTag->after;
    XmlTag tag;
    while (cursor < end) {
        int rc = NextXmlTag(cursor, end, &tag);
        if (rc <= 0) return FALSE;
        if (tag.nameLen == openTag->nameLen &&
            memcmp(tag.name, openTag->name, tag.nameLen) == 0) {
            if (tag.closing) {
                depth--;
                if (depth == 0) {
                    element->contentEnd = tag.start;
                    element->afterEnd = tag.after;
                    return TRUE;
                }
            } else if (!tag.selfClosing) {
                depth++;
            }
        }
        cursor = tag.after;
    }
    return FALSE;
}

static int FindNextXmlElement(const char *start, const char *end,
                              const char *name, XmlElement *element) {
    const char *cursor = start;
    XmlTag tag;
    while (cursor < end) {
        int rc = NextXmlTag(cursor, end, &tag);
        if (rc <= 0) return rc;
        if (!tag.closing && XmlTagNameIs(&tag, name)) {
            return FindXmlElementEnd(&tag, end, element) ? 1 : -1;
        }
        cursor = tag.after;
    }
    return 0;
}

static int FindNextDirectXmlChild(const char *start, const char *end,
                                  const char *name, XmlElement *element) {
    const char *cursor = start;
    XmlTag tag;
    while (cursor < end) {
        int rc = NextXmlTag(cursor, end, &tag);
        if (rc <= 0) return rc;
        if (tag.closing) return -1;

        XmlElement child;
        if (!FindXmlElementEnd(&tag, end, &child) || child.afterEnd > end) return -1;
        if (XmlTagNameIs(&tag, name)) {
            *element = child;
            return 1;
        }
        cursor = child.afterEnd;
    }
    return 0;
}

static BOOL AppendXmlText(XmlTextBuffer *buffer, const char *text, size_t len) {
    if (!buffer || !text ||
        len > SIZE_MAX - buffer->len ||
        buffer->len + len >= buffer->maxLen) {
        return FALSE;
    }

    size_t needed = buffer->len + len + 1;
    if (needed > buffer->cap) {
        size_t newCap = buffer->cap ? buffer->cap : 256;
        while (newCap < needed) {
            if (newCap > buffer->maxLen / 2) {
                newCap = buffer->maxLen;
                break;
            }
            newCap *= 2;
        }
        char *newData = (char*)realloc(buffer->data, newCap);
        if (!newData) return FALSE;
        buffer->data = newData;
        buffer->cap = newCap;
    }

    if (len > 0) memcpy(buffer->data + buffer->len, text, len);
    buffer->len += len;
    buffer->data[buffer->len] = 0;
    return TRUE;
}

static BOOL AppendXmlCodePoint(XmlTextBuffer *buffer, unsigned long codePoint) {
    char utf8[4];
    size_t len;
    if (codePoint == 0 || codePoint > 0x10FFFF ||
        (codePoint >= 0xD800 && codePoint <= 0xDFFF)) {
        return FALSE;
    }
    if (codePoint <= 0x7F) {
        utf8[0] = (char)codePoint;
        len = 1;
    } else if (codePoint <= 0x7FF) {
        utf8[0] = (char)(0xC0 | (codePoint >> 6));
        utf8[1] = (char)(0x80 | (codePoint & 0x3F));
        len = 2;
    } else if (codePoint <= 0xFFFF) {
        utf8[0] = (char)(0xE0 | (codePoint >> 12));
        utf8[1] = (char)(0x80 | ((codePoint >> 6) & 0x3F));
        utf8[2] = (char)(0x80 | (codePoint & 0x3F));
        len = 3;
    } else {
        utf8[0] = (char)(0xF0 | (codePoint >> 18));
        utf8[1] = (char)(0x80 | ((codePoint >> 12) & 0x3F));
        utf8[2] = (char)(0x80 | ((codePoint >> 6) & 0x3F));
        utf8[3] = (char)(0x80 | (codePoint & 0x3F));
        len = 4;
    }
    return AppendXmlText(buffer, utf8, len);
}

static BOOL AppendDecodedXmlText(XmlTextBuffer *buffer,
                                 const char *start, const char *end) {
    const char *p = start;
    while (p < end) {
        if (*p != '&') {
            const char *next = (const char*)memchr(p, '&', (size_t)(end - p));
            if (!next) next = end;
            if (!AppendXmlText(buffer, p, (size_t)(next - p))) return FALSE;
            p = next;
            continue;
        }

        struct {
            const char *entity;
            size_t len;
            char decoded;
        } entities[] = {
            {"&amp;", 5, '&'}, {"&lt;", 4, '<'}, {"&gt;", 4, '>'},
            {"&quot;", 6, '"'}, {"&apos;", 6, '\''}
        };
        BOOL decoded = FALSE;
        for (size_t i = 0; i < _countof(entities); i++) {
            if ((size_t)(end - p) >= entities[i].len &&
                memcmp(p, entities[i].entity, entities[i].len) == 0) {
                if (!AppendXmlText(buffer, &entities[i].decoded, 1)) return FALSE;
                p += entities[i].len;
                decoded = TRUE;
                break;
            }
        }
        if (decoded) continue;

        if ((size_t)(end - p) >= 4 && p[1] == '#') {
            const char *q = p + 2;
            int base = 10;
            if (q < end && (*q == 'x' || *q == 'X')) {
                base = 16;
                q++;
            }
            const char *digits = q;
            unsigned long value = 0;
            while (q < end && *q != ';') {
                int digit;
                if (*q >= '0' && *q <= '9') digit = *q - '0';
                else if (base == 16 && *q >= 'a' && *q <= 'f') digit = *q - 'a' + 10;
                else if (base == 16 && *q >= 'A' && *q <= 'F') digit = *q - 'A' + 10;
                else break;
                if (value > (0x10FFFFUL - (unsigned long)digit) / (unsigned long)base) {
                    break;
                }
                value = value * (unsigned long)base + (unsigned long)digit;
                q++;
            }
            if (q > digits && q < end && *q == ';' &&
                AppendXmlCodePoint(buffer, value)) {
                p = q + 1;
                continue;
            }
        }

        if (!AppendXmlText(buffer, p, 1)) return FALSE;
        p++;
    }
    return TRUE;
}

static void XmlEncodeForCData(const char *src, FILE *f) {
    if (!src || !f) return;
    for (const char *p = src; *p; p++) {
        if (strncmp(p, "]]>", 3) == 0) {
            fprintf(f, "]]]]><![CDATA[>");
            p += 2;
        } else {
            fputc(*p, f);
        }
    }
}

static char* ExtractTagContent(const char *start, const char *end,
                               const char *tagName, size_t maxLen) {
    if (!start || !end || end <= start || !tagName || maxLen < 2) return NULL;

    XmlElement field;
    if (FindNextDirectXmlChild(start, end, tagName, &field) != 1) return NULL;

    XmlTextBuffer output = {0};
    output.maxLen = maxLen;
    const char *p = field.contentStart;
    while (p < field.contentEnd) {
        if ((size_t)(field.contentEnd - p) >= 9 &&
            memcmp(p, "<![CDATA[", 9) == 0) {
            const char *close = FindBoundedText(p + 9, field.contentEnd, "]]>", 3);
            if (!close || !AppendXmlText(&output, p + 9, (size_t)(close - (p + 9)))) {
                free(output.data);
                return NULL;
            }
            p = close + 3;
            continue;
        }
        if ((size_t)(field.contentEnd - p) >= 4 &&
            memcmp(p, "<!--", 4) == 0) {
            const char *close = FindBoundedText(p + 4, field.contentEnd, "-->", 3);
            if (!close) {
                free(output.data);
                return NULL;
            }
            p = close + 3;
            continue;
        }
        if ((size_t)(field.contentEnd - p) >= 2 &&
            memcmp(p, "<?", 2) == 0) {
            const char *close = FindBoundedText(p + 2, field.contentEnd, "?>", 2);
            if (!close) {
                free(output.data);
                return NULL;
            }
            p = close + 2;
            continue;
        }
        if (*p == '<') {
            free(output.data);
            return NULL;
        }

        const char *next = (const char*)memchr(
            p, '<', (size_t)(field.contentEnd - p));
        if (!next) next = field.contentEnd;
        if (!AppendDecodedXmlText(&output, p, next)) {
            free(output.data);
            return NULL;
        }
        p = next;
    }

    if (!output.data) {
        output.data = (char*)malloc(1);
        if (!output.data) return NULL;
        output.data[0] = 0;
    }
    return output.data;
}

static char* ExtractTagText(const char *start, const char *end,
                            const char *tagName, size_t maxLen) {
    return ExtractTagContent(start, end, tagName, maxLen);
}

static int ExtractTagInt(const char *start, const char *end,
                           const char *tagName, int defaultVal) {
    char *text = ExtractTagContent(start, end, tagName, 32);
    if (!text) return defaultVal;

    char *p = text;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    char *numberEnd = NULL;
    errno = 0;
    /* 用 long long：Windows LLP64 下 long 与 int 同宽，原先的
       value >= INT_MIN && value <= INT_MAX 恒真，溢出完全拦不住。 */
    long long value = strtoll(p, &numberEnd, 10);
    while (numberEnd && (*numberEnd == ' ' || *numberEnd == '\t' ||
                         *numberEnd == '\r' || *numberEnd == '\n')) {
        numberEnd++;
    }
    BOOL valid = numberEnd && numberEnd != p && *numberEnd == 0 &&
                 errno != ERANGE && value >= INT_MIN && value <= INT_MAX;
    free(text);
    return valid ? (int)value : defaultVal;
}

static BOOL IsValidPasswordHashBlobData(const BYTE *blob, DWORD blobLen) {
    if (!blob || blobLen != PWD_BLOB_LEN) return FALSE;
    return blob[0] == PWD_MAGIC_OLD || blob[0] == PWD_MAGIC_NEW ||
           blob[0] == PWD_MAGIC_V2;
}

static char* EncodeBlobBase64(const BYTE *blob, DWORD blobLen) {
    DWORD textLen = 0;
    if (!blob || blobLen == 0 ||
        !CryptBinaryToStringA(blob, blobLen,
                              CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF,
                              NULL, &textLen)) {
        return NULL;
    }

    char *text = (char*)malloc(textLen);
    if (!text) return NULL;
    if (!CryptBinaryToStringA(blob, blobLen,
                              CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF,
                              text, &textLen)) {
        free(text);
        return NULL;
    }
    return text;
}

static BYTE* DecodePasswordHashBase64(const char *text, DWORD *blobLenOut) {
    DWORD blobLen = 0;
    if (blobLenOut) *blobLenOut = 0;
    if (!text || !*text ||
        !CryptStringToBinaryA(text, 0, CRYPT_STRING_BASE64,
                              NULL, &blobLen, NULL, NULL)) {
        return NULL;
    }

    BYTE *blob = (BYTE*)malloc(blobLen);
    if (!blob) return NULL;
    if (!CryptStringToBinaryA(text, 0, CRYPT_STRING_BASE64,
                              blob, &blobLen, NULL, NULL) ||
        !IsValidPasswordHashBlobData(blob, blobLen)) {
        SecureZeroMemory(blob, blobLen);
        free(blob);
        return NULL;
    }

    if (blobLenOut) *blobLenOut = blobLen;
    return blob;
}

void ExportToXML(HWND hwnd) {
    if (!EnsureCurrentNoteSaved(hwnd)) return;

    OPENFILENAMEW ofn = {0};
    WCHAR fileName[MAX_PATH] = L"notes_export.xml";
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"XML 文件\0*.xml\0所有文件\0*.*\0";
    ofn.lpstrFile = fileName;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = L"导出笔记为 XML";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameW(&ofn)) return;

    FILE *f = _wfopen(fileName, L"wb");
    if (!f) {
        MessageBoxW(hwnd, L"无法创建文件", L"错误", MB_ICONERROR);
        return;
    }

    fwrite("\xEF\xBB\xBF", 1, 3, f);
    fprintf(f, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
    fprintf(f, "<notes format_version=\"2\">\n");

    const char *sql =
        "SELECT id, title, content, created, modified, marked, encrypted, "
        "read_only, password_hash FROM notes ORDER BY id;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        fclose(f);
        DeleteFileW(fileName);
        MessageBoxW(hwnd, L"查询数据库失败", L"错误", MB_ICONERROR);
        return;
    }

    int rowCount = 0;
    int encryptedCount = 0;
    BOOL exportFailed = FALSE;
    int stepRc;
    while ((stepRc = sqlite3_step(stmt)) == SQLITE_ROW) {
        int id = sqlite3_column_int(stmt, 0);
        const char *title = (const char*)sqlite3_column_text(stmt, 1);
        const char *content = (const char*)sqlite3_column_text(stmt, 2);
        const char *created = (const char*)sqlite3_column_text(stmt, 3);
        const char *modified = (const char*)sqlite3_column_text(stmt, 4);
        int marked = sqlite3_column_int(stmt, 5);
        int encrypted = sqlite3_column_int(stmt, 6);
        int readOnly = sqlite3_column_int(stmt, 7);
        const BYTE *passwordHash = (const BYTE*)sqlite3_column_blob(stmt, 8);
        DWORD passwordHashLen = (DWORD)sqlite3_column_bytes(stmt, 8);
        char *passwordHashBase64 = NULL;

        if (encrypted) {
            if (!content ||
                (strncmp(content, "ENC1:", 5) != 0 &&
                 strncmp(content, "ENC2:", 5) != 0) ||
                !IsValidPasswordHashBlobData(passwordHash, passwordHashLen)) {
                exportFailed = TRUE;
                break;
            }
            passwordHashBase64 = EncodeBlobBase64(passwordHash, passwordHashLen);
            if (!passwordHashBase64) {
                exportFailed = TRUE;
                break;
            }
        }

        fprintf(f, "  <note id=\"%d\">\n", id);
        fprintf(f, "    <title><![CDATA[");
        XmlEncodeForCData(title ? title : "", f);
        fprintf(f, "]]></title>\n");
        fprintf(f, "    <content><![CDATA[");
        XmlEncodeForCData(content ? content : "", f);
        fprintf(f, "]]></content>\n");
        fprintf(f, "    <created><![CDATA[");
        XmlEncodeForCData(created ? created : "", f);
        fprintf(f, "]]></created>\n");
        fprintf(f, "    <modified><![CDATA[");
        XmlEncodeForCData(modified ? modified : "", f);
        fprintf(f, "]]></modified>\n");
        fprintf(f, "    <marked>%d</marked>\n", marked);
        fprintf(f, "    <encrypted>%d</encrypted>\n", encrypted);
        if (encrypted) {
            fprintf(f, "    <password_hash>%s</password_hash>\n",
                    passwordHashBase64);
            encryptedCount++;
        }
        fprintf(f, "    <read_only>%d</read_only>\n", readOnly);

        char tagsBuf[32768] = {0};
        int firstTag = 1;
        const char *tagSql = "SELECT t.name FROM tags t JOIN note_tags nt ON t.id = nt.tag_id WHERE nt.note_id = ? ORDER BY t.name;";
        sqlite3_stmt *tagStmt = NULL;
        if (sqlite3_prepare_v2(g_db, tagSql, -1, &tagStmt, NULL) == SQLITE_OK) {
            sqlite3_bind_int(tagStmt, 1, id);
            while (sqlite3_step(tagStmt) == SQLITE_ROW) {
                const char *tag = (const char*)sqlite3_column_text(tagStmt, 0);
                if (tag && tag[0]) {
                    size_t curLen = strlen(tagsBuf);
                    size_t tagLen = strlen(tag);
                    if (curLen + tagLen + 2 < sizeof(tagsBuf)) {
                        if (!firstTag) {
                            strcat_s(tagsBuf, sizeof(tagsBuf), ",");
                        }
                        strcat_s(tagsBuf, sizeof(tagsBuf), tag);
                        firstTag = 0;
                    } else {
                        break;
                    }
                }
            }
            sqlite3_finalize(tagStmt);
        }
        fprintf(f, "    <tags><![CDATA[");
        XmlEncodeForCData(tagsBuf, f);
        fprintf(f, "]]></tags>\n");
        fprintf(f, "  </note>\n");
        free(passwordHashBase64);
        rowCount++;
    }
    if (stepRc != SQLITE_DONE) exportFailed = TRUE;
    sqlite3_finalize(stmt);
    fprintf(f, "</notes>\n");
    /* 先分别取 ferror 与 fclose 结果，避免 ferror 为真时 || 短路而漏掉 fclose */
    int writeErr = ferror(f);
    int closeErr = fclose(f);
    if (writeErr || closeErr != 0) exportFailed = TRUE;

    if (exportFailed) {
        DeleteFileW(fileName);
        MessageBoxW(hwnd,
            L"导出失败：存在缺少有效密码哈希的加密笔记，或文件写入失败。",
            L"导出错误", MB_ICONERROR);
        UpdateStatusBar(L"XML 导出失败");
        return;
    }

    WCHAR msg[512];
    if (encryptedCount > 0) {
        swprintf_s(msg, _countof(msg),
                   L"成功导出 %d 条笔记（含 %d 条加密笔记）到 XML 文件。\n\n"
                   L"注意：为保证导入后能解密，XML 中包含加密笔记的密码校验哈希；"
                   L"请勿把该文件公开分享，仅作个人备份。",
                   rowCount, encryptedCount);
    } else {
        swprintf_s(msg, _countof(msg), L"成功导出 %d 条笔记到 XML 文件", rowCount);
    }
    MessageBoxW(hwnd, msg, L"导出完成", MB_ICONINFORMATION);
    UpdateStatusBar(L"XML 导出完成");
}

static BOOL NormalizeImportedTitle(char **titlePtr) {
    if (!titlePtr || !*titlePtr) return FALSE;

    int wideLen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                      *titlePtr, -1, NULL, 0);
    if (wideLen <= 0) return FALSE;

    WCHAR *wideTitle = (WCHAR*)malloc((size_t)wideLen * sizeof(WCHAR));
    if (!wideTitle) return FALSE;
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, *titlePtr, -1,
                            wideTitle, wideLen) <= 0) {
        free(wideTitle);
        return FALSE;
    }

    size_t titleLen = wcslen(wideTitle);
    if (titleLen > 255) {
        titleLen = 255;
        if (titleLen > 0 &&
            wideTitle[titleLen - 1] >= 0xD800 &&
            wideTitle[titleLen - 1] <= 0xDBFF &&
            wideTitle[titleLen] >= 0xDC00 &&
            wideTitle[titleLen] <= 0xDFFF) {
            titleLen--;
        }
        wideTitle[titleLen] = 0;
    }
    char *normalized = WideToUTF8(
        wideTitle[0] != 0 ? wideTitle : L"(无标题)");
    free(wideTitle);
    if (!normalized) return FALSE;

    free(*titlePtr);
    *titlePtr = normalized;
    return TRUE;
}

// ==================== XML 导入合并支持（V2.2） ====================

static char* NormalizeTitleUtf8(const char *utf8Title);
static void CsvInsertTagsForNote(int noteId, const char *tagsJoined);
static char* RtfAppendPlainText(const char *rtf, const char *plainUtf8);

typedef struct {
    int id;
    int encrypted;
    int readOnly;
    char *normTitle;
} XmlDbEntry;

static int XmlDbEntryCompare(const void *a, const void *b) {
    const XmlDbEntry *x = (const XmlDbEntry*)a;
    const XmlDbEntry *y = (const XmlDbEntry*)b;
    int c = strcmp(x->normTitle, y->normTitle);
    if (c != 0) return c;
    /* 三态比较：直接 x->id - y->id 在极端值下是有符号溢出 UB */
    return (x->id > y->id) - (x->id < y->id);
}

// bsearch 专用：只按标题比较（查找键 id=0 不会与库内 id 冲突）
static int XmlDbEntryCompareTitle(const void *a, const void *b) {
    const XmlDbEntry *x = (const XmlDbEntry*)a;
    const XmlDbEntry *y = (const XmlDbEntry*)b;
    return strcmp(x->normTitle, y->normTitle);
}

static void XmlFreeDbEntries(XmlDbEntry *entries, int count) {
    if (!entries) return;
    for (int i = 0; i < count; i++) free(entries[i].normTitle);
    free(entries);
}

// 添加后调用方负责在 dbCount>1 时重新 qsort 以维持 bsearch 有效性
static BOOL XmlDbIndexAdd(XmlDbEntry **arr, int *count, int *cap,
                          int id, int encrypted, int readOnly, char *normTitle) {
    if (!normTitle) return FALSE;
    if (*count == *cap) {
        int newCap = *cap > 0 ? *cap * 2 : 256;
        XmlDbEntry *grown = (XmlDbEntry*)realloc(
            *arr, (size_t)newCap * sizeof(XmlDbEntry));
        if (!grown) {
            free(normTitle);
            return FALSE;
        }
        *arr = grown;
        *cap = newCap;
    }
    (*arr)[*count].id = id;
    (*arr)[*count].encrypted = encrypted;
    (*arr)[*count].readOnly = readOnly;
    (*arr)[*count].normTitle = normTitle;
    (*count)++;
    return TRUE;
}

// 完全重复检测：标题+内容+加密信息一致（加密笔记要求密码哈希一致）
static BOOL XmlIsExactContentDup(const char *title, const char *content,
                                 int encrypted, const BYTE *passwordHash,
                                 DWORD passwordHashLen) {
    BOOL exists = FALSE;
    const char *checkSql =
        "SELECT encrypted, password_hash FROM notes "
        "WHERE title = ? AND content = ?;";
    sqlite3_stmt *checkStmt = NULL;
    if (sqlite3_prepare_v2(g_db, checkSql, -1, &checkStmt, NULL) != SQLITE_OK) {
        return FALSE;
    }
    sqlite3_bind_text(checkStmt, 1, title, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(checkStmt, 2, content, -1, SQLITE_TRANSIENT);
    while (sqlite3_step(checkStmt) == SQLITE_ROW) {
        int existingEncrypted = sqlite3_column_int(checkStmt, 0);
        if (!encrypted && !existingEncrypted) {
            exists = TRUE;
            break;
        }
        if (encrypted && existingEncrypted) {
            const BYTE *existingHash =
                (const BYTE*)sqlite3_column_blob(checkStmt, 1);
            DWORD existingHashLen =
                (DWORD)sqlite3_column_bytes(checkStmt, 1);
            if (IsValidPasswordHashBlobData(existingHash, existingHashLen) &&
                existingHashLen == passwordHashLen &&
                memcmp(existingHash, passwordHash, passwordHashLen) == 0) {
                exists = TRUE;
                break;
            }
        }
    }
    sqlite3_finalize(checkStmt);
    return exists;
}

// 生成不与索引冲突的重命名标题（"原标题(2)"、"(3)"…），宽字符层面保证 ≤255
// 若候选标题已存在且内容+加密信息完全一致（此前重命名导入过）→ 置 *isDuplicate
static char* XmlUniqueTitleUtf8(const char *baseTitle,
                                const XmlDbEntry *entries, int count,
                                const char *content, int encrypted,
                                const BYTE *passwordHash, DWORD passwordHashLen,
                                BOOL *isDuplicate) {
    if (isDuplicate) *isDuplicate = FALSE;
    WCHAR wBase[256];
    UTF8ToWide(baseTitle, wBase, _countof(wBase));
    size_t baseLen = wcslen(wBase);

    for (int n = 2; n <= 999; n++) {
        WCHAR suffix[16];
        swprintf_s(suffix, _countof(suffix), L"(%d)", n);
        size_t suffixLen = wcslen(suffix);
        size_t keep = (baseLen + suffixLen <= 255) ? baseLen : (255 - suffixLen);
        /* 截断点不能落在代理对中间：前一个字符若是高代理就回退一个字符 */
        if (keep > 0 && keep < baseLen &&
            wBase[keep - 1] >= 0xD800 && wBase[keep - 1] <= 0xDBFF) {
            keep--;
        }

        WCHAR wCand[280];
        wmemcpy(wCand, wBase, keep);
        wmemcpy(wCand + keep, suffix, suffixLen + 1);

        char *candUtf8 = WideToUTF8(wCand);
        if (!candUtf8) return NULL;
        char *candNorm = NormalizeTitleUtf8(candUtf8);
        BOOL clash = FALSE;
        if (candNorm) {
            XmlDbEntry key;
            key.normTitle = candNorm;
            key.id = 0;
            clash = (count > 0 &&
                     bsearch(&key, entries, (size_t)count, sizeof(XmlDbEntry),
                             XmlDbEntryCompareTitle) != NULL);
            free(candNorm);
        }
        if (!clash) return candUtf8;
        // 候选已存在：若内容完全一致 → 此前重命名导入过，幂等跳过
        if (content &&
            XmlIsExactContentDup(candUtf8, content, encrypted,
                                 passwordHash, passwordHashLen)) {
            if (isDuplicate) *isDuplicate = TRUE;
            free(candUtf8);
            return NULL;
        }
        free(candUtf8);
    }
    return NULL;
}

// RTF 正文起点：优先 \viewkind（RichEdit/本程序 RTF 均含），
// 次选 \pard，兜底扫描跳过头部控制字与头部目标组
static const char* XmlRtfBodyStart(const char *rtf) {
    const char *vk = strstr(rtf, "\\viewkind");
    if (vk) return vk;
    const char *pard = strstr(rtf, "\\pard");
    if (pard) return pard;

    const char *p = rtf + 5;  // 跳过 "{\rtf"
    while (*p && *p != '{') {
        if (*p == '\\') {
            p++;
            while (*p && ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z'))) p++;
            while (*p >= '0' && *p <= '9') p++;
            if (*p == ' ') p++;
        } else {
            p++;
        }
    }
    while (*p == '{') {
        const char *q = p + 1;
        BOOL headerGroup =
            strncmp(q, "\\fonttbl", 8) == 0 ||
            strncmp(q, "\\colortbl", 9) == 0 ||
            strncmp(q, "\\stylesheet", 11) == 0 ||
            strncmp(q, "\\info", 5) == 0 ||
            strncmp(q, "\\themedata", 10) == 0 ||
            strncmp(q, "\\latentstyles", 13) == 0 ||
            strncmp(q, "\\listtable", 10) == 0 ||
            strncmp(q, "\\listoverridetable", 18) == 0 ||
            strncmp(q, "\\colorschememapping", 20) == 0 ||
            (q[0] == '\\' && q[1] == '*');
        if (!headerGroup) break;
        const char *g = p;
        int depth = 0;
        while (*g) {
            if (*g == '{') depth++;
            else if (*g == '}' && --depth == 0) break;
            g++;
        }
        if (*g != '}') break;  // 组未闭合 → 从组起点当正文
        p = g + 1;
    }
    return p;
}

static int XmlHexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// 提取 RTF 头部 \ansicpg 声明的代码页；未声明时按 RTF 规范默认 1252。
// 命中位置若前一字符是反斜杠，说明是正文中被转义的 "\\ansicpg"，跳过。
static UINT XmlRtfCodepageOf(const char *rtf) {
    if (!rtf) return 1252;
    const char *cp = rtf;
    while ((cp = strstr(cp, "\\ansicpg")) != NULL) {
        if (cp == rtf || cp[-1] != '\\') break;
        cp++;
    }
    if (!cp) return 1252;
    const char *p = cp + 8;
    UINT value = 0;
    while (*p >= '0' && *p <= '9') {
        value = value * 10 + (UINT)(*p - '0');
        if (value > 65535) return 1252;
        p++;
    }
    return value ? value : 1252;
}

// 把正文里的 \'hh 十六进制字节按 srcCp 解码后重写为 \uNNNN? 转义
// （代码页无关，可安全嵌入任意 \ansicpg 头的文档）；其余字节逐单元原样
// 保留（\xx 转义连后续一个字符为一个单元，避免 \' 被二次解析）。
// 连续的 \'hh 会先聚合再整体解码，保证 GBK 等多字节字符不被拆散。
static char* XmlRtfReescapeBody(const char *body, UINT srcCp) {
    if (!body) return NULL;
    size_t len = strlen(body);
    if (len > (SIZE_MAX - 64) / 4) return NULL;
    size_t cap = len * 4 + 64;
    char *out = (char*)malloc(cap);
    if (!out) return NULL;
    size_t w = 0;

    unsigned char *run = NULL;
    size_t runLen = 0, runCap = 0;
    const char *p = body;
    BOOL failed = FALSE;

#define XML_RUN_ENSURE(need) do { \
    if (runLen + (need) > runCap) { \
        size_t newCap = runCap ? runCap * 2 : 64; \
        while (newCap < runLen + (need)) newCap *= 2; \
        unsigned char *grown = (unsigned char*)realloc(run, newCap); \
        if (!grown) { failed = TRUE; goto reescape_done; } \
        run = grown; runCap = newCap; \
    } \
} while (0)

#define XML_OUT_ENSURE(need) do { \
    if (w + (need) + 1 >= cap) { \
        size_t newCap = cap * 2; \
        while (newCap < w + (need) + 2) newCap *= 2; \
        char *grown = (char*)realloc(out, newCap); \
        if (!grown) { failed = TRUE; goto reescape_done; } \
        out = grown; cap = newCap; \
    } \
} while (0)

    while (*p && !failed) {
        int hi = -1, lo = -1;
        if (p[0] == '\\' && p[1] == '\'' &&
            (hi = XmlHexVal(p[2])) >= 0 && (lo = XmlHexVal(p[3])) >= 0) {
            XML_RUN_ENSURE(1);
            run[runLen++] = (unsigned char)(hi * 16 + lo);
            p += 4;
            continue;
        }
        if (runLen > 0) {
            int wlen = MultiByteToWideChar(srcCp, 0, (const char*)run,
                                           (int)runLen, NULL, 0);
            if (wlen <= 0) {
                XML_OUT_ENSURE(runLen);
                for (size_t i = 0; i < runLen; i++) out[w++] = '?';
            } else {
                WCHAR *wide = (WCHAR*)malloc((size_t)wlen * sizeof(WCHAR));
                if (wide && MultiByteToWideChar(srcCp, 0, (const char*)run,
                                                (int)runLen, wide, wlen) > 0) {
                    XML_OUT_ENSURE((size_t)wlen * 12 + 16);
                    for (int i = 0; i < wlen; i++) {
                        WCHAR c = wide[i];
                        if (c >= 0xD800 && c <= 0xDBFF &&
                            i + 1 < wlen &&
                            wide[i+1] >= 0xDC00 && wide[i+1] <= 0xDFFF) {
                            w += (size_t)sprintf_s(out + w, cap - w,
                                "\\u%d?\\u%d?",
                                (int)(SHORT)c, (int)(SHORT)wide[++i]);
                        } else if (c >= 0xD800 && c <= 0xDFFF) {
                            out[w++] = '?';  // 落单代理 → 替换
                        } else {
                            w += (size_t)sprintf_s(out + w, cap - w,
                                "\\u%d?", (int)(SHORT)c);
                        }
                    }
                } else {
                    failed = TRUE;
                }
                free(wide);
            }
            runLen = 0;
        }
        if (failed) break;
        size_t unit = (p[0] == '\\' && p[1]) ? 2 : 1;
        XML_OUT_ENSURE(unit);
        memcpy(out + w, p, unit);
        w += unit;
        p += unit;
    }
    if (!failed && runLen > 0) {
        int wlen = MultiByteToWideChar(srcCp, 0, (const char*)run,
                                       (int)runLen, NULL, 0);
        if (wlen <= 0) {
            XML_OUT_ENSURE(runLen);
            for (size_t i = 0; i < runLen; i++) out[w++] = '?';
        } else {
            WCHAR *wide = (WCHAR*)malloc((size_t)wlen * sizeof(WCHAR));
            if (wide && MultiByteToWideChar(srcCp, 0, (const char*)run,
                                            (int)runLen, wide, wlen) > 0) {
                XML_OUT_ENSURE((size_t)wlen * 12 + 16);
                for (int i = 0; i < wlen; i++) {
                    WCHAR c = wide[i];
                    if (c >= 0xD800 && c <= 0xDBFF &&
                        i + 1 < wlen &&
                        wide[i+1] >= 0xDC00 && wide[i+1] <= 0xDFFF) {
                        w += (size_t)sprintf_s(out + w, cap - w,
                            "\\u%d?\\u%d?",
                            (int)(SHORT)c, (int)(SHORT)wide[++i]);
                    } else if (c >= 0xD800 && c <= 0xDFFF) {
                        out[w++] = '?';
                    } else {
                        w += (size_t)sprintf_s(out + w, cap - w,
                            "\\u%d?", (int)(SHORT)c);
                    }
                }
            } else {
                failed = TRUE;
            }
            free(wide);
        }
    }

reescape_done:
    free(run);
    if (failed) {
        free(out);
        return NULL;
    }
    out[w] = 0;
    return out;
#undef XML_RUN_ENSURE
#undef XML_OUT_ENSURE
}

// 将 srcRtf 正文以分隔线并入 destRtf（与 CSV 追加结构一致：
// "\par\r\n---\par\r\n"），双方正文格式各自保留。
// 源/目标 \ansicpg 不一致时，源正文的 \'hh 十六进制字节会按目标头部的
// 代码页重新解码（如 GBK 字节对被当作 UTF-8）→ 中文乱码丢字。
// 此时先把 \'hh 按源代码页解码为 \uNNNN? 转义（代码页无关）再拼接。
/* 判断 srcBody[idx] 处字符是否被反斜杠转义：向前数连续反斜杠个数，
   奇数个表示该字符是字面量（如 \}\} 中的 }、\\par 中的 \par），
   偶数个表示它是真正的 RTF 结构符。修剪尾部时必须区分，否则会把字面
   文本当成结构符剥掉，留下悬挂反斜杠、破坏根组合法性。 */
static BOOL RtfCharIsEscapedAt(const char *s, size_t idx) {
    size_t n = 0;
    while (idx > 0 && s[idx - 1] == '\\') { n++; idx--; }
    return (n % 2) == 1;
}

static char* XmlMergeRtfContent(const char *destRtf, const char *srcRtf) {
    if (!destRtf || strncmp(destRtf, "{\\rtf", 5) != 0) return NULL;
    if (!srcRtf || strncmp(srcRtf, "{\\rtf", 5) != 0) return NULL;

    const char *lastBrace = strrchr(destRtf, '}');
    if (!lastBrace || lastBrace == destRtf) return NULL;
    const char *srcBody = XmlRtfBodyStart(srcRtf);
    if (!srcBody) return NULL;

    // 循环修剪尾部：CDATA 提取的正文末尾常带 XML 格式化换行（"...\r\n}"），
    // 顺序式"先查 } 再 trim"会让 } 躲在 \r\n 后逃过修剪被拼进目标正文，
    // 根组提前闭合、后续合并段全部落在根组外被 RichEdit 丢弃。
    // 因此 trim 空白 → 去 } → trim → 去 \par 须反复进行直到无变化。
    size_t bodyLen = strlen(srcBody);
    BOOL trimmed = TRUE;
    while (trimmed && bodyLen > 0) {
        trimmed = FALSE;
        while (bodyLen > 0 && (srcBody[bodyLen-1] == '\r' ||
                               srcBody[bodyLen-1] == '\n' ||
                               srcBody[bodyLen-1] == ' ' ||
                               srcBody[bodyLen-1] == '\t')) {
            bodyLen--;
            trimmed = TRUE;
        }
        if (bodyLen > 0 && srcBody[bodyLen-1] == '}' &&
            !RtfCharIsEscapedAt(srcBody, bodyLen - 1)) {
            bodyLen--;
            trimmed = TRUE;
            continue;
        }
        if (bodyLen >= 4 && memcmp(srcBody + bodyLen - 4, "\\par", 4) == 0 &&
            !RtfCharIsEscapedAt(srcBody, bodyLen - 4)) {
            bodyLen -= 4;  // 去掉正文末尾段落标记，避免合并后出现空段落
            trimmed = TRUE;
        }
    }
    if (bodyLen == 0) return NULL;

    const char *appendBody = srcBody;
    size_t appendLen = bodyLen;
    char *converted = NULL;
    const char *prefix = "";
    size_t prefixLen = 0;
    UINT srcCp = XmlRtfCodepageOf(srcRtf);
    if (srcCp != XmlRtfCodepageOf(destRtf)) {
        char *tmp = (char*)malloc(bodyLen + 1);
        if (tmp) {
            memcpy(tmp, srcBody, bodyLen);
            tmp[bodyLen] = 0;
            converted = XmlRtfReescapeBody(tmp, srcCp);
            free(tmp);
        }
        if (!converted) return NULL;
        appendBody = converted;
        appendLen = strlen(converted);
        // 重声明 \uc1，保证 \u? 的跳过语义不依赖外层文档
        prefix = "\\uc1 ";
        prefixLen = 5;
    }

    static const char *sep = "\\par\r\n---\\par\r\n";
    size_t destLen = (size_t)(lastBrace - destRtf);
    size_t sepLen = strlen(sep);
    if (destLen > SIZE_MAX - sepLen - prefixLen - appendLen - 2) {
        free(converted);
        return NULL;
    }

    char *out = (char*)malloc(destLen + sepLen + prefixLen + appendLen + 2);
    if (!out) {
        free(converted);
        return NULL;
    }
    memcpy(out, destRtf, destLen);
    memcpy(out + destLen, sep, sepLen);
    if (prefixLen) memcpy(out + destLen + sepLen, prefix, prefixLen);
    memcpy(out + destLen + sepLen + prefixLen, appendBody, appendLen);
    out[destLen + sepLen + prefixLen + appendLen] = '}';
    out[destLen + sepLen + prefixLen + appendLen + 1] = 0;
    free(converted);
    return out;
}

// XML 标签为逗号分隔，转为 CsvInsertTagsForNote 使用的竖线分隔
static char* XmlTagsCsvToPipes(const char *tagsCsv) {
    if (!tagsCsv || !tagsCsv[0]) return NULL;
    size_t len = strlen(tagsCsv);
    char *out = (char*)malloc(len + 1);
    if (!out) return NULL;
    for (size_t i = 0; i < len; i++) {
        out[i] = (tagsCsv[i] == ',') ? '|' : tagsCsv[i];
    }
    out[len] = 0;
    return out;
}

// 纯文本换行统一为 \n（编辑器保存的是 \r\n，CSV 导入的是 \n，
// RichEdit 重新提取的是 \r\n；不统一会导致合并幂等判断失配、重复追加）
static void XmlNormalizePlainNewlines(char *s) {
    if (!s) return;
    char *w = s;
    for (char *r = s; *r; r++) {
        if (r[0] == '\r' && r[1] == '\n') continue;  // \r\n → \n（保留后面的 \n）
        if (r[0] == '\r') { *w++ = '\n'; continue; }
        *w++ = *r;
    }
    *w = 0;
}

// 同标题明文笔记合并：内容追加（幂等）、标签并集、创建取早、修改取晚、置顶取或
// 返回 -1 = 失败；0 = 已合并追加；1 = 内容相同未重复追加
static int XmlMergeNoteIntoDb(int dbId, const char *content, const char *plainText,
                              const char *created, const char *modified,
                              int marked, const char *tagsCsv) {
    sqlite3_stmt *selStmt = NULL;
    if (sqlite3_prepare_v2(g_db,
        "SELECT content, plain_text, created, modified, marked FROM notes "
        "WHERE id = ?;",
        -1, &selStmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_int(selStmt, 1, dbId);
    if (sqlite3_step(selStmt) != SQLITE_ROW) {
        sqlite3_finalize(selStmt);
        return -1;
    }

    const char *oldContent  = (const char*)sqlite3_column_text(selStmt, 0);
    const char *oldPlain    = (const char*)sqlite3_column_text(selStmt, 1);
    const char *oldCreated  = (const char*)sqlite3_column_text(selStmt, 2);
    const char *oldModified = (const char*)sqlite3_column_text(selStmt, 3);
    int oldMarked = sqlite3_column_int(selStmt, 4);

    char *oldPlainFallback = NULL;
    const char *oldPlainSafe = (oldPlain && oldPlain[0]) ? oldPlain : "";
    if (!oldPlainSafe[0] && oldContent && oldContent[0]) {
        oldPlainFallback = RtfToPlainTextUTF8(oldContent);
        oldPlainSafe = oldPlainFallback ? oldPlainFallback : "";
    }
    char *oldPlainNorm = _strdup(oldPlainSafe);
    if (!oldPlainNorm) {
        free(oldPlainFallback);
        sqlite3_finalize(selStmt);
        return -1;
    }
    XmlNormalizePlainNewlines(oldPlainNorm);
    size_t oldLen = strlen(oldPlainNorm);
    size_t plainLen = plainText ? strlen(plainText) : 0;

    // 幂等：内容完全相同，或库内已含此前合并过的相同内容段 → 不再追加。
    // 段在开头（old 以 plainText + 分隔线起头）时无 "\n---\n" 前缀可匹配，
    // 需单独判断，否则重复导入会把首段内容再追加一次
    BOOL identical = (plainLen > 0 && strcmp(oldPlainNorm, plainText) == 0);
    if (!identical && plainLen > 0 && oldLen >= plainLen + 5) {
        char *mergedSig = (char*)malloc(plainLen + 6);
        if (mergedSig) {
            sprintf_s(mergedSig, plainLen + 6, "\n---\n%s", plainText);
            /* 命中后必须校验段边界：否则"…\n---\n<前缀>"这种只匹配到开头
               的情况会被误判为"已合并"，导致本该追加的内容被跳过。 */
            const char *hit = strstr(oldPlainNorm, mergedSig);
            while (hit && !identical) {
                const char *tail = hit + plainLen + 5;
                if (*tail == 0 || strncmp(tail, "\n---\n", 5) == 0) identical = TRUE;
                else hit = strstr(tail, mergedSig);
            }
            free(mergedSig);
        }
    }
    if (!identical && plainLen > 0 && oldLen >= plainLen + 5 &&
        strncmp(oldPlainNorm, plainText, plainLen) == 0 &&
        memcmp(oldPlainNorm + plainLen, "\n---\n", 5) == 0) {
        identical = TRUE;
    }

    char *newPlain = NULL;
    char *newContent = NULL;
    if (identical || plainLen == 0) {
        newPlain = _strdup(oldPlainNorm);
        if (oldContent && oldContent[0]) newContent = _strdup(oldContent);
    } else {
        size_t newLen = oldLen + 5 + plainLen;
        newPlain = (char*)malloc(newLen + 1);
        if (newPlain) {
            if (oldLen == 0) {
                /* 目标原本是空笔记：不能带前导 "\n---\n" */
                memcpy(newPlain, plainText, plainLen + 1);
            } else {
                sprintf_s(newPlain, newLen + 1, "%s\n---\n%s", oldPlainNorm, plainText);
            }
        }
        if (oldContent && oldContent[0]) {
            newContent = XmlMergeRtfContent(oldContent, content ? content : "");
        } else {
            newContent = _strdup(content ? content : "");
        }
    }
    if (newPlain && !newContent) {
        // RTF 结构合并失败 → 退化为纯文本追加（丢失导入侧格式但保证内容完整）
        if (!identical && plainLen > 0 && oldLen > 0 && oldContent && oldContent[0]) {
            newContent = RtfAppendPlainText(oldContent, plainText);
        }
        if (!newContent) newContent = ConvertPlainToRtf(newPlain);
    }

    int result;
    if (!newPlain || !newContent) {
        result = -1;
    } else {
        const char *inCreated  = (created  && created[0])  ? created  : "";
        const char *inModified = (modified && modified[0]) ? modified : "";
        const char *finalCreated =
            (oldCreated && oldCreated[0] &&
             (!inCreated[0] || strcmp(oldCreated, inCreated) <= 0))
                ? oldCreated : inCreated;
        const char *finalModified =
            (oldModified && oldModified[0] &&
             (!inModified[0] || strcmp(oldModified, inModified) >= 0))
                ? oldModified : inModified;

        const char *updateSql =
            "UPDATE notes SET content = ?, plain_text = ?, created = ?, "
            "modified = ?, marked = ? WHERE id = ?;";
        sqlite3_stmt *updStmt = NULL;
        result = 0;
        if (sqlite3_prepare_v2(g_db, updateSql, -1, &updStmt, NULL) == SQLITE_OK) {
            sqlite3_bind_text(updStmt, 1, newContent, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(updStmt, 2, newPlain, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(updStmt, 3, finalCreated, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(updStmt, 4, finalModified, -1, SQLITE_TRANSIENT);
            sqlite3_bind_int (updStmt, 5, oldMarked || marked ? 1 : 0);
            sqlite3_bind_int (updStmt, 6, dbId);
            if (sqlite3_step(updStmt) == SQLITE_DONE) {
                result = identical ? 1 : 0;
                char *tagsPipes = XmlTagsCsvToPipes(tagsCsv);
                if (tagsPipes) {
                    CsvInsertTagsForNote(dbId, tagsPipes);
                    free(tagsPipes);
                }
            } else {
                result = -1;
            }
            sqlite3_finalize(updStmt);
        } else {
            result = -1;
        }
    }

    free(newPlain);
    free(newContent);
    free(oldPlainFallback);
    free(oldPlainNorm);
    sqlite3_finalize(selStmt);
    return result;
}

void ImportFromXML(HWND hwnd) {
    if (!EnsureCurrentNoteSaved(hwnd)) return;

    OPENFILENAMEW ofn = {0};
    WCHAR fileName[MAX_PATH] = L"";
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"XML 文件\0*.xml\0所有文件\0*.*\0";
    ofn.lpstrFile = fileName;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = L"从 XML 导入笔记";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&ofn)) return;

    FILE *f = _wfopen(fileName, L"rb");
    if (!f) {
        MessageBoxW(hwnd, L"无法打开文件", L"错误", MB_ICONERROR);
        return;
    }
    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsize <= 0 || fsize > 200 * 1024 * 1024) {
        fclose(f);
        MessageBoxW(hwnd, L"文件大小异常（超过 200MB 或为空）", L"错误", MB_ICONERROR);
        return;
    }
    char *xmlData = (char*)malloc((size_t)fsize + 1);
    if (!xmlData) { fclose(f); return; }
    size_t readLen = fread(xmlData, 1, (size_t)fsize, f);
    fclose(f);
    xmlData[readLen] = 0;

    char *xmlBody = xmlData;
    if (readLen >= 3 &&
        (unsigned char)xmlData[0] == 0xEF &&
        (unsigned char)xmlData[1] == 0xBB &&
        (unsigned char)xmlData[2] == 0xBF) {
        xmlBody += 3;
    }

    const char *xmlEnd = xmlBody + strlen(xmlBody);
    XmlElement notesRoot;
    if (FindNextXmlElement(xmlBody, xmlEnd, "notes", &notesRoot) != 1) {
        MessageBoxW(hwnd, L"XML 根节点无效或文件结构已损坏。",
                    L"导入错误", MB_ICONERROR);
        free(xmlData);
        return;
    }

    // 建立库内规范化标题索引（用于同标题合并与加密/只读冲突重命名）
    XmlDbEntry *dbIndex = NULL;
    int dbCount = 0, dbCap = 0;
    {
        sqlite3_stmt *stmt = NULL;
        if (sqlite3_prepare_v2(g_db,
            "SELECT id, title, encrypted, read_only FROM notes;",
            -1, &stmt, NULL) == SQLITE_OK) {
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                const char *dbTitle = (const char*)sqlite3_column_text(stmt, 1);
                char *norm = NormalizeTitleUtf8(dbTitle ? dbTitle : "");
                if (!norm) continue;
                XmlDbIndexAdd(&dbIndex, &dbCount, &dbCap,
                              sqlite3_column_int(stmt, 0),
                              sqlite3_column_int(stmt, 2),
                              sqlite3_column_int(stmt, 3), norm);
            }
            sqlite3_finalize(stmt);
        }
        if (dbCount > 1)
            qsort(dbIndex, (size_t)dbCount, sizeof(XmlDbEntry), XmlDbEntryCompare);
    }

    BOOL txnActive = FALSE;
    if (sqlite3_exec(g_db, "BEGIN TRANSACTION;", NULL, NULL, NULL) == SQLITE_OK) {
        txnActive = TRUE;
    } else {
        XmlFreeDbEntries(dbIndex, dbCount);
        MessageBoxW(hwnd, L"无法开始数据库事务，导入已中止。", L"错误", MB_ICONERROR);
        free(xmlData);
        return;
    }

    int imported = 0, renamed = 0, merged = 0, mergedSame = 0;
    int skipped = 0, parseErrors = 0;
    const char *cursor = notesRoot.contentStart;

    while (cursor < notesRoot.contentEnd) {
        XmlElement note;
        int noteRc = FindNextDirectXmlChild(
            cursor, notesRoot.contentEnd, "note", &note);
        if (noteRc == 0) break;
        if (noteRc < 0) {
            parseErrors++;
            break;
        }

        const char *noteBodyStart = note.contentStart;
        const char *noteEnd = note.contentEnd;
        char  *title     = ExtractTagContent(noteBodyStart, noteEnd, "title",    1024 * 1024);
        char  *content   = ExtractTagContent(noteBodyStart, noteEnd, "content",  10 * 1024 * 1024); 
        char  *created   = ExtractTagText   (noteBodyStart, noteEnd, "created",  100);
        char  *modified  = ExtractTagText   (noteBodyStart, noteEnd, "modified", 100);
        char  *tagsStr   = ExtractTagContent(noteBodyStart, noteEnd, "tags",     32768);
        char  *passwordHashText =
            ExtractTagText(noteBodyStart, noteEnd, "password_hash", 256);
        int    marked    = ExtractTagInt    (noteBodyStart, noteEnd, "marked",   0);
        int    encrypted = ExtractTagInt    (noteBodyStart, noteEnd, "encrypted",0);
        int    readOnly  = ExtractTagInt    (noteBodyStart, noteEnd, "read_only",0);
        DWORD  passwordHashLen = 0;
        BYTE  *passwordHash = NULL;
        char  *plainText = NULL;
        BOOL   validNote = (title != NULL && content != NULL);

        if (validNote && !NormalizeImportedTitle(&title)) {
            validNote = FALSE;
        }

        if (validNote && encrypted == 1) {
            if (strncmp(content, "ENC1:", 5) != 0 &&
                strncmp(content, "ENC2:", 5) != 0) {
                validNote = FALSE;
            } else {
                passwordHash = DecodePasswordHashBase64(passwordHashText,
                                                        &passwordHashLen);
                if (!passwordHash) validNote = FALSE;
            }
        } else if (validNote && encrypted == 0) {
            if (strncmp(content, "ENC1:", 5) == 0 ||
                strncmp(content, "ENC2:", 5) == 0) {
                validNote = FALSE;
            } else {
                size_t foundBytes = 0;
                if (RtfContainsOversizedImage(
                        content, MAX_PASTE_IMAGE_BYTES, &foundBytes)) {
                    validNote = FALSE;
                } else {
                    plainText = RtfToPlainTextUTF8(content);
                    if (plainText) XmlNormalizePlainNewlines(plainText);
                    if (!plainText) validNote = FALSE;
                }
            }
        } else {
            validNote = FALSE;
        }

        // 规范化标题匹配库内索引（同标题 → 合并或冲突重命名）
        char *normTitle = NULL;
        XmlDbEntry *hit = NULL;
        BOOL dupRenameSkip = FALSE;
        if (validNote) {
            normTitle = NormalizeTitleUtf8(title);
            if (normTitle && dbCount > 0) {
                XmlDbEntry key;
                key.normTitle = normTitle;
                key.id = 0;
                hit = (XmlDbEntry*)bsearch(&key, dbIndex, (size_t)dbCount,
                                           sizeof(XmlDbEntry),
                                           XmlDbEntryCompareTitle);
                if (hit) {
                    while (hit > dbIndex &&
                           strcmp(hit[-1].normTitle, hit->normTitle) == 0) {
                        hit--;  // 同标题多条时取 id 最小的一条
                    }
                }
            }
        }

        // 完全重复（标题+内容+加密信息一致）→ 跳过，保证整库重复导入幂等
        BOOL exists = FALSE;
        if (validNote && hit) {
            exists = XmlIsExactContentDup(title, content, encrypted,
                                          passwordHash, passwordHashLen);
        }

        BOOL mergeDone = FALSE;
        if (validNote && hit && !exists &&
            !encrypted && !hit->encrypted && !hit->readOnly) {
            // 同标题明文且库内非只读 → 内容合并（幂等追加 + 字段并集）
            int mergeRc = XmlMergeNoteIntoDb(hit->id, content, plainText,
                                             created, modified, marked,
                                             tagsStr);
            if (mergeRc < 0) {
                parseErrors++;
            } else {
                merged++;
                if (mergeRc > 0) mergedSame++;
            }
            mergeDone = TRUE;
        } else if (validNote && hit && !exists) {
            // 加密/只读冲突：重命名后新增（"标题(2)"），交由用户在界面手动处理
            BOOL dupRename = FALSE;
            char *newTitle = XmlUniqueTitleUtf8(title, dbIndex, dbCount, content,
                                                encrypted, passwordHash,
                                                passwordHashLen, &dupRename);
            if (newTitle) {
                free(title);
                title = newTitle;
            } else if (dupRename) {
                // 此前重命名导入过且内容完全一致 → 幂等跳过（尾部统一计数）
                validNote = FALSE;
                dupRenameSkip = TRUE;
            } else {
                validNote = FALSE;  // 无法生成唯一标题 → 按解析失败处理
            }
        }

        if (validNote && !exists && !mergeDone) {
            const char *insertSql =
                "INSERT INTO notes "
                "(title, content, plain_text, created, modified, marked, "
                "encrypted, password_hash, read_only) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?);";
            sqlite3_stmt *insStmt = NULL;
            if (sqlite3_prepare_v2(g_db, insertSql, -1, &insStmt, NULL) == SQLITE_OK) {
                sqlite3_bind_text(insStmt, 1, title,    -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(insStmt, 2, content,  -1, SQLITE_TRANSIENT);
                if (encrypted) {
                    sqlite3_bind_null(insStmt, 3);
                } else {
                    sqlite3_bind_text(insStmt, 3, plainText, -1, SQLITE_TRANSIENT);
                }
                sqlite3_bind_text(insStmt, 4, created ? created : "", -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(insStmt, 5, modified ? modified : "", -1, SQLITE_TRANSIENT);
                sqlite3_bind_int (insStmt, 6, marked);
                sqlite3_bind_int (insStmt, 7, encrypted);
                if (encrypted) {
                    sqlite3_bind_blob(insStmt, 8, passwordHash,
                                      (int)passwordHashLen, SQLITE_TRANSIENT);
                } else {
                    sqlite3_bind_null(insStmt, 8);
                }
                sqlite3_bind_int (insStmt, 9, readOnly);

                if (sqlite3_step(insStmt) == SQLITE_DONE) {
                    if (hit) renamed++; else imported++;
                    int newId = (int)sqlite3_last_insert_rowid(g_db);

                    // 注册进标题索引：文件内同标题后续记录可正确合并/重命名
                    char *newNorm = NormalizeTitleUtf8(title);
                    if (newNorm) {
                        XmlDbIndexAdd(&dbIndex, &dbCount, &dbCap,
                                      newId, encrypted, readOnly, newNorm);
                        if (dbCount > 1)
                            qsort(dbIndex, (size_t)dbCount,
                                  sizeof(XmlDbEntry), XmlDbEntryCompare);
                    }

                    if (tagsStr && tagsStr[0]) {
                        int wlen = MultiByteToWideChar(CP_UTF8, 0, tagsStr, -1, NULL, 0);
                        if (wlen > 0) {
                            WCHAR *wTags = (WCHAR*)malloc((size_t)wlen * sizeof(WCHAR));
                            if (wTags) {
                                MultiByteToWideChar(CP_UTF8, 0, tagsStr, -1, wTags, wlen);
                                WCHAR *saveptr = NULL;
                                WCHAR *token = wcstok_s(wTags, L",", &saveptr);
                                while (token) {
                                    while (*token == L' ' || *token == L'\t') token++;
                                    if (*token) {
                                        WCHAR *endp = token + wcslen(token) - 1;
                                        while (endp > token && (*endp == L' ' || *endp == L'\t' ||
                                                                *endp == L'\r' || *endp == L'\n')) {
                                            *endp-- = 0;
                                        }
                                    }
                                    if (*token) {
                                        int tokLen = WideCharToMultiByte(CP_UTF8, 0, token, -1, NULL, 0, NULL, NULL);
                                        if (tokLen > 1) {
                                            char *tokUtf8 = (char*)malloc(tokLen);
                                            if (tokUtf8) {
                                                WideCharToMultiByte(CP_UTF8, 0, token, -1, tokUtf8, tokLen, NULL, NULL);

                                                sqlite3_stmt *tagStmt = NULL;
                                                if (sqlite3_prepare_v2(g_db,
                                                    "INSERT OR IGNORE INTO tags (name) VALUES (?);",
                                                    -1, &tagStmt, NULL) == SQLITE_OK) {
                                                    sqlite3_bind_text(tagStmt, 1, tokUtf8, -1, SQLITE_TRANSIENT);
                                                    sqlite3_step(tagStmt);
                                                    sqlite3_finalize(tagStmt);
                                                }

                                                int tagId = 0;
                                                if (sqlite3_prepare_v2(g_db,
                                                    "SELECT id FROM tags WHERE name = ?;",
                                                    -1, &tagStmt, NULL) == SQLITE_OK) {
                                                    sqlite3_bind_text(tagStmt, 1, tokUtf8, -1, SQLITE_TRANSIENT);
                                                    if (sqlite3_step(tagStmt) == SQLITE_ROW) {
                                                        tagId = sqlite3_column_int(tagStmt, 0);
                                                    }
                                                    sqlite3_finalize(tagStmt);
                                                }

                                                if (tagId > 0) {
                                                    if (sqlite3_prepare_v2(g_db,
                                                        "INSERT OR IGNORE INTO note_tags (note_id, tag_id) VALUES (?, ?);",
                                                        -1, &tagStmt, NULL) == SQLITE_OK) {
                                                        sqlite3_bind_int(tagStmt, 1, newId);
                                                        sqlite3_bind_int(tagStmt, 2, tagId);
                                                        sqlite3_step(tagStmt);
                                                        sqlite3_finalize(tagStmt);
                                                    }
                                                }
                                                free(tokUtf8);
                                            }
                                        }
                                    }
                                    token = wcstok_s(NULL, L",", &saveptr);
                                }
                                free(wTags);
                            }
                        }
                    }
                } else {
                    parseErrors++;
                }
                sqlite3_finalize(insStmt);
            } else {
                parseErrors++;
            }
        } else if (exists || dupRenameSkip) {
            skipped++;
        } else if (mergeDone) {
            // 已按合并处理，无需插入
        } else {
            parseErrors++;
        }

        if (passwordHash) {
            SecureZeroMemory(passwordHash, passwordHashLen);
            free(passwordHash);
        }
        if (plainText) {
            SecureZeroMemory(plainText, strlen(plainText));
            free(plainText);
        }
        if (normTitle) free(normTitle);
        free(title);
        free(content);
        free(created);
        free(modified);
        free(tagsStr);
        free(passwordHashText);

        cursor = note.afterEnd;
    }

    BOOL commitFailed = FALSE;
    if (txnActive) {
        int totalDone = imported + renamed + merged;
        if (parseErrors > 0 && totalDone == 0) {
            sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
            txnActive = FALSE;
        } else if (parseErrors > 0 && totalDone > 0) {
            WCHAR qMsg[512];
            swprintf_s(qMsg, _countof(qMsg),
                L"导入过程中有 %d 条笔记解析失败，已成功新增 %d 条、合并 %d 条。\n\n"
                L"是否保留已成功导入的笔记？\n"
                L"  是 = 保留已导入的笔记\n"
                L"  否 = 全部回滚", parseErrors, imported + renamed, merged);
            int dlgResult = MessageBoxW(hwnd, qMsg, L"部分导入成功",
                MB_ICONQUESTION | MB_YESNO);
            if (dlgResult == IDYES) {
                if (sqlite3_exec(g_db, "COMMIT;", NULL, NULL, NULL) != SQLITE_OK) {
                    sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
                    imported = 0; renamed = 0; merged = 0; mergedSame = 0;
                    commitFailed = TRUE;
                }
            } else {
                sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
                imported = 0; renamed = 0; merged = 0; mergedSame = 0;
            }
            txnActive = FALSE;
        } else {
            if (sqlite3_exec(g_db, "COMMIT;", NULL, NULL, NULL) != SQLITE_OK) {
                sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
                imported = 0; renamed = 0; merged = 0; mergedSame = 0;
                commitFailed = TRUE;
            }
            txnActive = FALSE;
        }
    }
    XmlFreeDbEntries(dbIndex, dbCount);
    free(xmlData);

    WCHAR msg[512];
    if (commitFailed) {
        wcscpy_s(msg, _countof(msg),
                 L"导入失败：无法提交数据库事务，所有更改已回滚");
    } else if (parseErrors > 0) {
        swprintf_s(msg, _countof(msg),
            L"导入完成：新增 %d 条，冲突重命名 %d 条，合并 %d 条（内容相同 %d 条），"
            L"跳过重复 %d 条，解析失败 %d 条",
            imported, renamed, merged, mergedSame, skipped, parseErrors);
    } else if (imported + renamed + merged > 0) {
        swprintf_s(msg, _countof(msg),
            L"导入完成：新增 %d 条，冲突重命名 %d 条，合并 %d 条（内容相同 %d 条），"
            L"跳过重复 %d 条",
            imported, renamed, merged, mergedSame, skipped);
    } else if (skipped > 0) {
        wcscpy_s(msg, _countof(msg),
                 L"导入完成：笔记均与库内现有记录重复，无需导入");
    } else {
        wcscpy_s(msg, _countof(msg),
                 L"导入完成：XML 文件中没有可导入的笔记");
    }
    MessageBoxW(hwnd, msg,
                commitFailed ? L"导入失败" : L"导入完成",
                commitFailed ? MB_ICONERROR : MB_ICONINFORMATION);
    UpdateStatusBar(msg);

    WCHAR keyword[SEARCH_KEYWORD_MAX] = L"", tagFilter[128] = L"所有笔记";
    GetWindowTextW(g_hSearch, keyword, SEARCH_KEYWORD_MAX);
    if (GetWindowTextLengthW(g_hTagFilter) > 0) {
        GetWindowTextW(g_hTagFilter, tagFilter, 128);
    } else {
        wcscpy(tagFilter, L"所有笔记");
    }
    RefreshNoteList(keyword, tagFilter);
}

// ==================== CSV 导入导出功能（V2.0） ====================

#define CSV_MAX_FILE_BYTES   (100ULL * 1024 * 1024)
#define CSV_MAX_ROWS         100000
#define CSV_PLAIN_ENCRYPTED  "[已加密]"

typedef struct {
    char **fields;   // 每个字段为独立分配的 UTF-8 C 字符串
    int count;
} CsvLine;

typedef struct {
    char *title;     // 规范化后的 UTF-8 标题（匹配键）
    char *plain;     // UTF-8 纯文本（字段内换行已统一为 \n）
    char *tags;      // UTF-8，多个标签用 '|' 连接，各标签已 trim
    char created[20];
    char modified[20];
    int marked;
    int encrypted;
    int readOnly;
    int dbId;        // 合并目标的数据库 id（仅 action==CSV_ACTION_MERGE 有效）
    int action;      // CSV_ACTION_*
} CsvRow;

#define CSV_ACTION_INSERT 0
#define CSV_ACTION_MERGE  1
#define CSV_ACTION_DUP    2
#define CSV_ACTION_ENC    3
#define CSV_ACTION_RO     4

typedef struct {
    int id;
    int encrypted;
    int readOnly;
    char *normTitle;
} CsvDbEntry;

// ---------- Title 规范化 ----------
// 规则：trim 首尾空白（含全角空格）→ 连续空白合并为单空格 →
//       纯英文字母单词：单单词全大写、多单词首字母大写；含非字母的单词保持原样
static WCHAR* NormalizeTitleW(const WCHAR *raw) {
    static const WCHAR *fallback = L"(无标题)";
    if (!raw) return _wcsdup(fallback);

    size_t rawLen = wcslen(raw);
    WCHAR *cleaned = (WCHAR*)malloc((rawLen + 1) * sizeof(WCHAR));
    if (!cleaned) return _wcsdup(fallback);

    size_t w = 0;
    BOOL pendingSpace = FALSE;
    for (size_t i = 0; i < rawLen; i++) {
        WCHAR ch = raw[i];
        if (ch == L' ' || ch == L'\t' || ch == 0x3000 ||
            ch == L'\r' || ch == L'\n') {
            if (w > 0) pendingSpace = TRUE;
            continue;
        }
        if (pendingSpace) { cleaned[w++] = L' '; pendingSpace = FALSE; }
        cleaned[w++] = ch;
    }
    cleaned[w] = 0;

    if (w == 0) {
        free(cleaned);
        return _wcsdup(fallback);
    }

    int wordCount = 1;
    for (size_t i = 0; i < w; i++) {
        if (cleaned[i] == L' ') wordCount++;
    }

    size_t i = 0;
    while (i < w) {
        size_t start = i;
        while (i < w && cleaned[i] != L' ') i++;
        size_t len = i - start;

        BOOL allAlpha = (len > 0);
        for (size_t k = start; k < start + len; k++) {
            if (!((cleaned[k] >= L'a' && cleaned[k] <= L'z') ||
                  (cleaned[k] >= L'A' && cleaned[k] <= L'Z'))) {
                allAlpha = FALSE;
                break;
            }
        }
        if (allAlpha) {
            if (wordCount == 1) {
                for (size_t k = start; k < start + len; k++) {
                    if (cleaned[k] >= L'a' && cleaned[k] <= L'z')
                        cleaned[k] = (WCHAR)(cleaned[k] - L'a' + L'A');
                }
            } else {
                if (cleaned[start] >= L'a' && cleaned[start] <= L'z')
                    cleaned[start] = (WCHAR)(cleaned[start] - L'a' + L'A');
                for (size_t k = start + 1; k < start + len; k++) {
                    if (cleaned[k] >= L'A' && cleaned[k] <= L'Z')
                        cleaned[k] = (WCHAR)(cleaned[k] - L'A' + L'a');
                }
            }
        }
        i++; // 跳过词间空格
    }
    return cleaned;
}

static char* NormalizeTitleUtf8(const char *utf8Title) {
    if (!utf8Title) return NULL;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8Title, -1, NULL, 0);
    if (wlen <= 0) return NULL;
    WCHAR *wbuf = (WCHAR*)malloc((size_t)wlen * sizeof(WCHAR));
    if (!wbuf) return NULL;
    if (MultiByteToWideChar(CP_UTF8, 0, utf8Title, -1, wbuf, wlen) == 0) {
        free(wbuf);
        return NULL;
    }
    WCHAR *norm = NormalizeTitleW(wbuf);
    free(wbuf);
    if (!norm) return NULL;
    char *out = WideToUTF8(norm);
    free(norm);
    return out;
}

// ---------- CSV 字段写出（RFC 4180） ----------
static void CsvWriteUtf8Field(FILE *f, const char *field) {
    if (!field) field = "";
    BOOL needQuote = FALSE;
    for (const char *p = field; *p; p++) {
        if (*p == ',' || *p == '"' || *p == '\r' || *p == '\n') {
            needQuote = TRUE;
            break;
        }
    }
    if (!needQuote) {
        fputs(field, f);
        return;
    }
    fputc('"', f);
    for (const char *p = field; *p; p++) {
        if (*p == '"') fputc('"', f);
        fputc(*p, f);
    }
    fputc('"', f);
}

// ---------- 时间 / 布尔 / 标签字段解析 ----------
static void CsvNowUtc(char *buf, size_t cap) {
    time_t now = time(NULL);
    struct tm *tmv = gmtime(&now);
    if (!tmv || cap < 20) {
        if (cap > 0) buf[0] = 0;
        return;
    }
    strftime(buf, cap, "%Y-%m-%d %H:%M:%S", tmv);
}

static void CsvParseTimeField(const char *input, char *out, size_t outCap,
                              int *warnCount) {
    if (outCap < 20) return;
    if (!input) input = "";
    while (*input == ' ' || *input == '\t') input++;

    char tmp[64];
    size_t i = 0;
    while (input[i] && i < sizeof(tmp) - 1) {
        tmp[i] = (input[i] == '/') ? '-' : input[i];
        i++;
    }
    while (i > 0 && (tmp[i-1] == ' ' || tmp[i-1] == '\t')) i--;
    tmp[i] = 0;

    BOOL ok = FALSE;
    if (i == 19) {
        ok = (tmp[4] == '-' && tmp[7] == '-' && tmp[10] == ' ' &&
              tmp[13] == ':' && tmp[16] == ':');
        for (size_t k = 0; ok && k < 19; k++) {
            if (k == 4 || k == 7 || k == 10 || k == 13 || k == 16) continue;
            if (tmp[k] < '0' || tmp[k] > '9') ok = FALSE;
        }
        if (ok) memcpy(out, tmp, 20);
    } else if (i == 10) {
        ok = (tmp[4] == '-' && tmp[7] == '-');
        for (size_t k = 0; ok && k < 10; k++) {
            if (k == 4 || k == 7) continue;
            if (tmp[k] < '0' || tmp[k] > '9') ok = FALSE;
        }
        if (ok) sprintf_s(out, outCap, "%.10s 00:00:00", tmp);
    }
    if (!ok) {
        CsvNowUtc(out, outCap);
        if (warnCount) (*warnCount)++;
    }
}

static int CsvParseBoolField(const char *s) {
    if (!s) return 0;
    char tmp[32];
    size_t i = 0;
    while (*s == ' ' || *s == '\t') s++;
    while (s[i] && i < sizeof(tmp) - 1) { tmp[i] = s[i]; i++; }
    while (i > 0 && (tmp[i-1] == ' ' || tmp[i-1] == '\t')) i--;
    tmp[i] = 0;
    if (i == 0) return 0;
    if (tmp[0] == '1' && i == 1) return 1;
    if (_stricmp(tmp, "true") == 0) return 1;
    if (strcmp(tmp, "是") == 0) return 1;
    return 0;
}

static BOOL CsvIsWideBlank(WCHAR ch) {
    return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n' ||
           ch == 0x3000;
}

static char* CsvNormalizeTagsUtf8(const char *tagsCsv) {
    if (!tagsCsv || !tagsCsv[0]) return _strdup("");
    int wlen = MultiByteToWideChar(CP_UTF8, 0, tagsCsv, -1, NULL, 0);
    if (wlen <= 0) return _strdup("");
    WCHAR *src = (WCHAR*)malloc((size_t)wlen * sizeof(WCHAR));
    if (!src) return _strdup("");
    if (MultiByteToWideChar(CP_UTF8, 0, tagsCsv, -1, src, wlen) == 0) {
        free(src);
        return _strdup("");
    }

    size_t srcLen = wcslen(src);
    WCHAR *dst = (WCHAR*)malloc((srcLen + 2) * sizeof(WCHAR));
    if (!dst) { free(src); return _strdup(""); }
    size_t dw = 0;

    WCHAR *p = src;
    while (*p) {
        while (*p == L'|') p++;
        if (!*p) break;
        WCHAR *start = p;
        while (*p && *p != L'|') p++;
        WCHAR *s2 = start, *e2 = p;
        while (s2 < e2 && CsvIsWideBlank(*s2)) s2++;
        while (e2 > s2 && CsvIsWideBlank(*(e2 - 1))) e2--;
        if (e2 > s2) {
            if (dw > 0) dst[dw++] = L'|';
            wmemcpy(dst + dw, s2, (size_t)(e2 - s2));
            dw += (size_t)(e2 - s2);
        }
    }
    dst[dw] = 0;
    char *out = WideToUTF8(dst);
    free(src);
    free(dst);
    return out ? out : _strdup("");
}

// ---------- CSV 状态机解析（RFC 4180，UTF-8 字节级安全） ----------
static void CsvFreeLine(CsvLine *line) {
    if (!line->fields) {
        line->count = 0;
        return;
    }
    for (int i = 0; i < line->count; i++) free(line->fields[i]);
    free(line->fields);
    line->fields = NULL;
    line->count = 0;
}

static BOOL CsvLineAddField(CsvLine *line, char *field) {
    if (!field) return FALSE;
    if ((line->count % 16) == 0) {
        char **grown = (char**)realloc(
            line->fields, (size_t)(line->count + 16) * sizeof(char*));
        if (!grown) { free(field); return FALSE; }
        line->fields = grown;
    }
    line->fields[line->count++] = field;
    return TRUE;
}

static CsvLine* ParseCsvLines(const char *data, size_t len, int *outLineCount) {
    *outLineCount = 0;
    if (!data || len == 0) return NULL;

    CsvLine *lines = NULL;
    int lineCount = 0, lineCap = 0;

    char *fbuf = (char*)malloc(256);
    size_t fbufLen = 0, fbufCap = 256;
    if (!fbuf) return NULL;

    CsvLine cur = {0};
    BOOL inQuotes = FALSE;
    const char *p = data, *end = data + len;
    BOOL failed = FALSE;

#define CSV_PUSH_BYTE(ch) do { \
    if (fbufLen + 1 >= fbufCap) { \
        size_t newCap = fbufCap * 2; \
        char *grown = (char*)realloc(fbuf, newCap); \
        if (!grown) { failed = TRUE; goto csv_done; } \
        fbuf = grown; fbufCap = newCap; \
    } \
    fbuf[fbufLen++] = (char)(ch); \
} while (0)

#define CSV_END_FIELD() do { \
    CSV_PUSH_BYTE(0); \
    fbufLen = 0; \
    if (!CsvLineAddField(&cur, _strdup(fbuf))) { failed = TRUE; goto csv_done; } \
} while (0)

#define CSV_END_LINE() do { \
    if (cur.count > 1 || (cur.count == 1 && cur.fields[0][0])) { \
        if (lineCount == lineCap) { \
            int newCap = lineCap ? lineCap * 2 : 64; \
            CsvLine *grown = (CsvLine*)realloc( \
                lines, (size_t)newCap * sizeof(CsvLine)); \
            if (!grown) { failed = TRUE; goto csv_done; } \
            lines = grown; lineCap = newCap; \
        } \
        lines[lineCount++] = cur; \
        cur.fields = NULL; cur.count = 0; \
    } else { \
        CsvFreeLine(&cur); \
    } \
} while (0)

    while (p < end) {
        char ch = *p;
        if (inQuotes) {
            if (ch == '"') {
                if (p + 1 < end && p[1] == '"') { CSV_PUSH_BYTE('"'); p += 2; continue; }
                inQuotes = FALSE;
                p++;
                continue;
            }
            if (ch == '\r') {
                if (p + 1 < end && p[1] == '\n') p++;
                CSV_PUSH_BYTE('\n');
                p++;
                continue;
            }
            CSV_PUSH_BYTE(ch);
            p++;
            continue;
        }
        if (ch == '"') {
            inQuotes = TRUE;
            p++;
            continue;
        }
        if (ch == ',') {
            CSV_END_FIELD();
            p++;
            continue;
        }
        if (ch == '\r' || ch == '\n') {
            if (ch == '\r' && p + 1 < end && p[1] == '\n') p++;
            p++;
            CSV_END_FIELD();
            CSV_END_LINE();
            continue;
        }
        CSV_PUSH_BYTE(ch);
        p++;
    }

    if (fbufLen > 0 || cur.count > 0 || inQuotes) {
        CSV_END_FIELD();
        CSV_END_LINE();
    }

csv_done:
#undef CSV_END_LINE
#undef CSV_END_FIELD
#undef CSV_PUSH_BYTE
    free(fbuf);
    if (failed) {
        CsvFreeLine(&cur);
        for (int i = 0; i < lineCount; i++) CsvFreeLine(&lines[i]);
        free(lines);
        return NULL;
    }
    *outLineCount = lineCount;
    return lines;
}

static const char *const g_csvColumns[9] = {
    "id", "title", "plain_text", "tags", "created", "modified",
    "marked", "encrypted", "read_only"
};

static BOOL CsvValidateHeader(CsvLine *line) {
    if (!line || line->count < 9) return FALSE;
    for (int i = 0; i < 9; i++) {
        if (!line->fields[i] ||
            strcmp(line->fields[i], g_csvColumns[i]) != 0) return FALSE;
    }
    return TRUE;
}

static void CsvFreeRow(CsvRow *row) {
    if (!row) return;
    free(row->title);
    free(row->plain);
    free(row->tags);
    row->title = NULL;
    row->plain = NULL;
    row->tags = NULL;
}

static BOOL CsvBuildRow(CsvLine *line, CsvRow *row, int *timeWarnings) {
    memset(row, 0, sizeof(*row));
    if (!line || line->count < 9) return FALSE;

    row->title = NormalizeTitleUtf8(line->fields[1]);
    if (!row->title) return FALSE;
    row->plain = _strdup(line->fields[2] ? line->fields[2] : "");
    row->tags = CsvNormalizeTagsUtf8(line->fields[3]);
    if (!row->plain || !row->tags) {
        CsvFreeRow(row);
        return FALSE;
    }
    CsvParseTimeField(line->fields[4], row->created, sizeof(row->created), timeWarnings);
    CsvParseTimeField(line->fields[5], row->modified, sizeof(row->modified), timeWarnings);
    row->marked = CsvParseBoolField(line->fields[6]);
    row->encrypted = CsvParseBoolField(line->fields[7]);
    row->readOnly = CsvParseBoolField(line->fields[8]);
    return TRUE;
}

// ---------- RTF 追加（合并时保留原有格式） ----------
static char* CsvEscapeRtfText(const char *plain) {
    if (!plain) plain = "";
    size_t textLen = strlen(plain);
    if (textLen > (SIZE_MAX - 64) / 8) return NULL;
    size_t cap = textLen * 8 + 64;
    char *out = (char*)malloc(cap);
    if (!out) return NULL;
    size_t w = 0;

    const unsigned char *c = (const unsigned char*)plain;
    const unsigned char *end = c + textLen;

    while (c < end) {
        // \u-32768?\u-32768? 含结尾符最长 19 字节，余量需 >19 才不会截断
        if (w + 32 >= cap) {
            size_t newCap = cap * 2;
            char *grown = (char*)realloc(out, newCap);
            if (!grown) { free(out); return NULL; }
            out = grown; cap = newCap;
        }
        unsigned char ch = *c;
        if (ch == '\\') { out[w++] = '\\'; out[w++] = '\\'; c++; }
        else if (ch == '{') { out[w++] = '\\'; out[w++] = '{'; c++; }
        else if (ch == '}') { out[w++] = '\\'; out[w++] = '}'; c++; }
        else if (ch == '\n') {
            out[w++] = '\\'; out[w++] = 'p'; out[w++] = 'a'; out[w++] = 'r';
            out[w++] = '\r'; out[w++] = '\n'; c++;
        }
        else if (ch == '\r') { c++; }
        else if (ch == '\t') {
            out[w++] = '\\'; out[w++] = 't'; out[w++] = 'a'; out[w++] = 'b';
            out[w++] = ' '; c++;
        }
        else if (ch < 0x20) {
            sprintf_s(out + w, cap - w, "\\'%02x", ch);
            w += 4; c++;
        }
        else if (ch < 0x80) { out[w++] = (char)ch; c++; }
        else {
            unsigned int codepoint = 0;
            int need = 1;
            if      ((ch & 0xE0) == 0xC0) need = 2;
            else if ((ch & 0xF0) == 0xE0) need = 3;
            else if ((ch & 0xF8) == 0xF0) need = 4;

            /* 游离续字节（0x80-0xBF）或非法首字节（0xF8-0xFF）时 need 仍是 1，
               校验循环空转后必然落进下方 4 字节解码分支，无条件读 c[1..3] ——
               位于缓冲区尾部时越界读最多 3 字节（XML 导入无整文件校验可达）。 */
            if (need == 1) { out[w++] = '?'; c++; continue; }

            if (c + need > end) { out[w++] = '?'; c++; continue; }
            BOOL valid = TRUE;
            for (int i = 1; i < need; i++) {
                if ((c[i] & 0xC0) != 0x80) { valid = FALSE; break; }
            }
            if (!valid) { out[w++] = '?'; c++; continue; }

            if (need == 2) {
                codepoint = ((ch & 0x1F) << 6) | (c[1] & 0x3F); c += 2;
            } else if (need == 3) {
                codepoint = ((ch & 0x0F) << 12) | ((c[1] & 0x3F) << 6) | (c[2] & 0x3F); c += 3;
            } else {
                codepoint = ((ch & 0x07) << 18) | ((c[1] & 0x3F) << 12) |
                            ((c[2] & 0x3F) << 6) | (c[3] & 0x3F); c += 4;
            }

            if (codepoint > 0xFFFF) {
                int high = 0xD800 + (int)((codepoint - 0x10000) >> 10);
                int low  = 0xDC00 + (int)((codepoint - 0x10000) & 0x3FF);
                sprintf_s(out + w, cap - w, "\\u%d?\\u%d?", (int)(SHORT)high, (int)(SHORT)low);
                w += strlen(out + w);
            } else {
                sprintf_s(out + w, cap - w, "\\u%d?", (int)(SHORT)codepoint);
                w += strlen(out + w);
            }
        }
    }
    out[w] = 0;
    return out;
}

static char* RtfAppendPlainText(const char *rtf, const char *plainUtf8) {
    if (!rtf || rtf[0] == 0 || strncmp(rtf, "{\\rtf", 5) != 0) return NULL;

    const char *end = rtf + strlen(rtf);
    while (end > rtf && (end[-1] == '\r' || end[-1] == '\n' || end[-1] == ' ' || end[-1] == '\t'))
        end--;
    const char *lastBrace = (end > rtf && end[-1] == '}') ? end - 1 : strrchr(rtf, '}');
    if (!lastBrace || lastBrace == rtf) return NULL;

    char *esc = CsvEscapeRtfText(plainUtf8 ? plainUtf8 : "");
    if (!esc) return NULL;

    static const char *sep = "\\par\r\n---\\par\r\n";
    size_t prefixLen = (size_t)(lastBrace - rtf);
    size_t sepLen = strlen(sep);
    size_t escLen = strlen(esc);
    if (prefixLen > SIZE_MAX - sepLen - escLen - 2) {
        free(esc);
        return NULL;
    }
    char *out = (char*)malloc(prefixLen + sepLen + escLen + 2);
    if (!out) {
        free(esc);
        return NULL;
    }
    memcpy(out, rtf, prefixLen);
    memcpy(out + prefixLen, sep, sepLen);
    memcpy(out + prefixLen + sepLen, esc, escLen);
    out[prefixLen + sepLen + escLen] = '}';
    out[prefixLen + sepLen + escLen + 1] = 0;
    free(esc);
    return out;
}

// ---------- 标签写入（INSERT OR IGNORE 天然实现并集） ----------
static void CsvInsertTagsForNote(int noteId, const char *tagsJoined) {
    if (noteId <= 0 || !tagsJoined || !tagsJoined[0]) return;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, tagsJoined, -1, NULL, 0);
    if (wlen <= 0) return;
    WCHAR *wTags = (WCHAR*)malloc((size_t)wlen * sizeof(WCHAR));
    if (!wTags) return;
    if (MultiByteToWideChar(CP_UTF8, 0, tagsJoined, -1, wTags, wlen) == 0) {
        free(wTags);
        return;
    }

    WCHAR *p = wTags;
    while (*p) {
        while (*p == L'|') p++;
        if (!*p) break;
        WCHAR *start = p;
        while (*p && *p != L'|') p++;
        WCHAR *s2 = start, *e2 = p;
        while (s2 < e2 && CsvIsWideBlank(*s2)) s2++;
        while (e2 > s2 && CsvIsWideBlank(*(e2 - 1))) e2--;
        if (e2 > s2) {
            WCHAR tmp[256];
            size_t len = (size_t)(e2 - s2);
            if (len > 255) len = 255;
            wmemcpy(tmp, s2, len);
            tmp[len] = 0;
            char *tagUtf8 = WideToUTF8(tmp);
            if (tagUtf8) {
                sqlite3_stmt *tagStmt = NULL;
                if (sqlite3_prepare_v2(g_db,
                    "INSERT OR IGNORE INTO tags (name) VALUES (?);",
                    -1, &tagStmt, NULL) == SQLITE_OK) {
                    sqlite3_bind_text(tagStmt, 1, tagUtf8, -1, SQLITE_TRANSIENT);
                    sqlite3_step(tagStmt);
                    sqlite3_finalize(tagStmt);
                }
                int tagId = 0;
                if (sqlite3_prepare_v2(g_db,
                    "SELECT id FROM tags WHERE name = ?;",
                    -1, &tagStmt, NULL) == SQLITE_OK) {
                    sqlite3_bind_text(tagStmt, 1, tagUtf8, -1, SQLITE_TRANSIENT);
                    if (sqlite3_step(tagStmt) == SQLITE_ROW)
                        tagId = sqlite3_column_int(tagStmt, 0);
                    sqlite3_finalize(tagStmt);
                }
                if (tagId > 0) {
                    if (sqlite3_prepare_v2(g_db,
                        "INSERT OR IGNORE INTO note_tags (note_id, tag_id) VALUES (?, ?);",
                        -1, &tagStmt, NULL) == SQLITE_OK) {
                        sqlite3_bind_int(tagStmt, 1, noteId);
                        sqlite3_bind_int(tagStmt, 2, tagId);
                        sqlite3_step(tagStmt);
                        sqlite3_finalize(tagStmt);
                    }
                }
                free(tagUtf8);
            }
        }
    }
    free(wTags);
}

// ---------- CSV 导出 ----------
void ExportToCSV(HWND hwnd) {
    if (!g_db) return;
    if (!EnsureCurrentNoteSaved(hwnd)) return;

    OPENFILENAMEW ofn = {0};
    WCHAR fileName[MAX_PATH] = L"notes_export.csv";
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"CSV 文件\0*.csv\0所有文件\0*.*\0";
    ofn.lpstrFile = fileName;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = L"导出笔记为 CSV";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameW(&ofn)) return;

    FILE *f = _wfopen(fileName, L"wb");
    if (!f) {
        MessageBoxW(hwnd, L"无法创建文件", L"错误", MB_ICONERROR);
        return;
    }

    fwrite("\xEF\xBB\xBF", 1, 3, f);
    fprintf(f, "id,title,plain_text,tags,created,modified,marked,encrypted,read_only\r\n");

    const char *sql =
        "SELECT id, title, content, plain_text, created, modified, marked, "
        "encrypted, read_only FROM notes ORDER BY id;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        fclose(f);
        DeleteFileW(fileName);
        MessageBoxW(hwnd, L"查询数据库失败", L"错误", MB_ICONERROR);
        return;
    }

    int exported = 0;
    BOOL exportFailed = FALSE;
    BOOL tagsTruncated = FALSE;
    BOOL tagQueryFailed = FALSE;
    int stepRc = SQLITE_ROW;
    while ((stepRc = sqlite3_step(stmt)) == SQLITE_ROW) {
        int id = sqlite3_column_int(stmt, 0);
        const char *title = (const char*)sqlite3_column_text(stmt, 1);
        const char *content = (const char*)sqlite3_column_text(stmt, 2);
        const char *plainText = (const char*)sqlite3_column_text(stmt, 3);
        const char *created = (const char*)sqlite3_column_text(stmt, 4);
        const char *modified = (const char*)sqlite3_column_text(stmt, 5);
        int marked = sqlite3_column_int(stmt, 6);
        int encrypted = sqlite3_column_int(stmt, 7);
        int readOnly = sqlite3_column_int(stmt, 8);

        char *normTitle = NormalizeTitleUtf8(title ? title : "");
        char *plainOut = NULL;
        if (encrypted) {
            plainOut = _strdup(CSV_PLAIN_ENCRYPTED);
        } else if (plainText && plainText[0]) {
            plainOut = _strdup(plainText);
        } else {
            char *extracted = RtfToPlainTextUTF8(content ? content : "");
            plainOut = extracted ? extracted : _strdup("");
        }
        if (!normTitle || !plainOut) {
            free(normTitle);
            free(plainOut);
            exportFailed = TRUE;
            break;
        }

        char tagsBuf[32768] = {0};
        int firstTag = 1;
        const char *tagSql =
            "SELECT t.name FROM tags t JOIN note_tags nt ON t.id = nt.tag_id "
            "WHERE nt.note_id = ? ORDER BY t.name;";
        sqlite3_stmt *tagStmt = NULL;
        if (sqlite3_prepare_v2(g_db, tagSql, -1, &tagStmt, NULL) == SQLITE_OK) {
            sqlite3_bind_int(tagStmt, 1, id);
            int tagRc = SQLITE_ROW;
            while ((tagRc = sqlite3_step(tagStmt)) == SQLITE_ROW) {
                const char *tag = (const char*)sqlite3_column_text(tagStmt, 0);
                if (tag && tag[0]) {
                    size_t curLen = strlen(tagsBuf);
                    size_t tagLen = strlen(tag);
                    if (curLen + tagLen + 2 < sizeof(tagsBuf)) {
                        if (!firstTag) strcat_s(tagsBuf, sizeof(tagsBuf), "|");
                        strcat_s(tagsBuf, sizeof(tagsBuf), tag);
                        firstTag = 0;
                    } else {
                        /* 标签超出 32KB 缓冲：记录下来，完成提示里必须告知用户 */
                        tagsTruncated = TRUE;
                        break;
                    }
                }
            }
            /* 步进出错（BUSY/ERROR）会让循环提前退出，不检查就会静默丢掉该笔记的全部标签 */
            if (tagRc != SQLITE_DONE && tagRc != SQLITE_ROW) tagQueryFailed = TRUE;
            sqlite3_finalize(tagStmt);
        } else {
            tagQueryFailed = TRUE;
        }

        fprintf(f, "%d,", id);
        CsvWriteUtf8Field(f, normTitle);
        fputc(',', f);
        CsvWriteUtf8Field(f, plainOut);
        fputc(',', f);
        CsvWriteUtf8Field(f, tagsBuf);
        fputc(',', f);
        CsvWriteUtf8Field(f, created ? created : "");
        fputc(',', f);
        CsvWriteUtf8Field(f, modified ? modified : "");
        fprintf(f, ",%d,%d,%d\r\n", marked, encrypted, readOnly);
        exported++;

        free(normTitle);
        free(plainOut);
    }
    sqlite3_finalize(stmt);
    /* 步进错误（BUSY/ERROR）会让循环提前退出，不检查就会静默导出残缺文件 */
    BOOL queryFailed = FALSE;
    if (!exportFailed && stepRc != SQLITE_DONE) { exportFailed = TRUE; queryFailed = TRUE; }
    if (tagQueryFailed) { exportFailed = TRUE; queryFailed = TRUE; }
    BOOL ioFailed = (ferror(f) != 0);
    if (fclose(f) != 0) ioFailed = TRUE;
    if (ioFailed) exportFailed = TRUE;

    if (exportFailed) {
        DeleteFileW(fileName);
        MessageBoxW(hwnd,
            ioFailed ? L"导出失败：文件写入出错（磁盘已满或路径不可写）"
                     : (queryFailed ? L"导出失败：读取数据库时出错，导出文件已删除，请重试。"
                                    : L"导出失败：内存不足"),
            L"错误", MB_ICONERROR);
        return;
    }

    WCHAR msg[512];
    swprintf_s(msg, _countof(msg),
               L"导出完成：共 %d 条笔记\n\n"
               L"说明：加密笔记以占位文本导出；\n不包含 RTF 富文本格式。",
               exported);
    if (tagsTruncated) {
        wcscat_s(msg, _countof(msg),
                 L"\n\n⚠ 部分笔记标签总量超过 32KB 缓冲，标签未完整导出。");
    }
    MessageBoxW(hwnd, msg, L"导出 CSV", MB_ICONINFORMATION);
    UpdateStatusBar(L"CSV 导出完成");
}

// ---------- CSV 导入 ----------
typedef struct {
    int origIndex;
    CsvRow *row;
} CsvDedupEntry;

// '|' 分隔标签取并集，保持左侧原有顺序，新标签按右侧出现顺序追加。
// 上界：左侧长度 + '|' + 右侧全部 ≤ strlen(a)+1+strlen(b)，含结尾符。
static char* CsvMergeTagUnion(const char *a, const char *b) {
    if (!a) a = "";
    if (!b) b = "";
    if (!a[0]) return _strdup(b);
    if (!b[0]) return _strdup(a);
    size_t cap = strlen(a) + 1 + strlen(b) + 1;
    char *out = (char*)malloc(cap);
    if (!out) return NULL;
    strcpy_s(out, cap, a);
    size_t w = strlen(out);
    const char *p = b;
    while (*p) {
        while (*p == '|') p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != '|') p++;
        size_t segLen = (size_t)(p - start);
        BOOL found = FALSE;
        const char *q = out;
        while (q && *q) {
            const char *bar = strchr(q, '|');
            size_t l = bar ? (size_t)(bar - q) : strlen(q);
            if (l == segLen && memcmp(q, start, segLen) == 0) { found = TRUE; break; }
            q = bar ? bar + 1 : NULL;
        }
        if (!found) {
            out[w++] = '|';
            memcpy(out + w, start, segLen);
            w += segLen;
            out[w] = 0;
        }
    }
    return out;
}

// CSV 文件内同标题行合并到保留行：内容追加（幂等）、标签并集、
// 创建时间取早、修改时间取晚、置顶取 OR。调用方需保证双方均非加密行。
static void CsvMergeDupRow(CsvRow *dst, const CsvRow *src) {
    const char *dp = dst->plain ? dst->plain : "";
    const char *sp = src->plain ? src->plain : "";
    size_t dpLen = strlen(dp), spLen = strlen(sp);
    if (spLen > 0) {
        BOOL dup = (dpLen == spLen && memcmp(dp, sp, spLen) == 0);
        if (!dup && dpLen >= spLen + 5) {
            char *sig = (char*)malloc(spLen + 6);
            if (sig) {
                sprintf_s(sig, spLen + 6, "\n---\n%s", sp);
                if (strstr(dp, sig)) dup = TRUE;
                free(sig);
            }
        }
        if (!dup) {
            char *merged = (char*)malloc(dpLen + spLen + 6);
            if (merged) {
                if (dpLen == 0) {
                    /* 保留行原本为空：不能带前导 "\n---\n" */
                    memcpy(merged, sp, spLen + 1);
                } else {
                    sprintf_s(merged, dpLen + spLen + 6, "%s\n---\n%s", dp, sp);
                }
                free(dst->plain);
                dst->plain = merged;
            }
        }
    }
    if (src->tags && src->tags[0]) {
        char *uni = CsvMergeTagUnion(dst->tags ? dst->tags : "", src->tags);
        if (uni) { free(dst->tags); dst->tags = uni; }
    }
    if (src->created[0] && strcmp(src->created, dst->created) < 0)
        strcpy_s(dst->created, sizeof(dst->created), src->created);
    if (src->modified[0] && strcmp(src->modified, dst->modified) > 0)
        strcpy_s(dst->modified, sizeof(dst->modified), src->modified);
    dst->marked = dst->marked || src->marked;
}

static int CsvDedupCompare(const void *a, const void *b) {
    const CsvDedupEntry *x = (const CsvDedupEntry*)a;
    const CsvDedupEntry *y = (const CsvDedupEntry*)b;
    int c = strcmp(x->row->title, y->row->title);
    if (c != 0) return c;
    return x->origIndex - y->origIndex;
}

static int CsvDbEntryCompare(const void *a, const void *b) {
    const CsvDbEntry *x = (const CsvDbEntry*)a;
    const CsvDbEntry *y = (const CsvDbEntry*)b;
    int c = strcmp(x->normTitle, y->normTitle);
    if (c != 0) return c;
    /* 三态比较：直接 x->id - y->id 在极端值下是有符号溢出 UB */
    return (x->id > y->id) - (x->id < y->id);
}

// bsearch 专用：只按标题比较。查找键的 id=0 永远不等于库内 id（>=1），
// 若复用 CsvDbEntryCompare，标题命中时仍返回非 0，bsearch 必然落空。
static int CsvDbEntryCompareTitle(const void *a, const void *b) {
    const CsvDbEntry *x = (const CsvDbEntry*)a;
    const CsvDbEntry *y = (const CsvDbEntry*)b;
    return strcmp(x->normTitle, y->normTitle);
}

void ImportFromCSV(HWND hwnd) {
    if (!g_db) return;
    if (!EnsureCurrentNoteSaved(hwnd)) return;

    OPENFILENAMEW ofn = {0};
    WCHAR fileName[MAX_PATH] = L"";
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"CSV 文件\0*.csv\0所有文件\0*.*\0";
    ofn.lpstrFile = fileName;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = L"从 CSV 导入笔记";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&ofn)) return;

    FILE *f = _wfopen(fileName, L"rb");
    if (!f) {
        MessageBoxW(hwnd, L"无法打开文件", L"错误", MB_ICONERROR);
        return;
    }
    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsize <= 0 || (unsigned long long)fsize > CSV_MAX_FILE_BYTES) {
        fclose(f);
        MessageBoxW(hwnd, L"文件大小异常（超过 100MB 或为空）", L"错误", MB_ICONERROR);
        return;
    }
    char *data = (char*)malloc((size_t)fsize + 1);
    if (!data) { fclose(f); return; }
    size_t dataLen = fread(data, 1, (size_t)fsize, f);
    fclose(f);
    data[dataLen] = 0;

    // 去 UTF-8 BOM
    char *csvBody = data;
    if (dataLen >= 3 &&
        (unsigned char)data[0] == 0xEF &&
        (unsigned char)data[1] == 0xBB &&
        (unsigned char)data[2] == 0xBF) {
        csvBody += 3;
        dataLen -= 3;
    }

    // 编码校验：GBK/ANSI/UTF-16 文件静默导入会产生乱码数据
    if (dataLen > 0 &&
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                            csvBody, (int)dataLen, NULL, 0) == 0) {
        free(data);
        MessageBoxW(hwnd,
                    L"CSV 文件编码无效（要求 UTF-8）。\n\n"
                    L"若是 Excel 或其他工具导出的 ANSI/GBK 文件，\n"
                    L"请先另存为 UTF-8 编码后重试。",
                    L"导入错误", MB_ICONERROR);
        return;
    }

    int lineCount = 0;
    CsvLine *lines = ParseCsvLines(csvBody, dataLen, &lineCount);
    free(data);
    if (!lines || !CsvValidateHeader(&lines[0])) {
        if (lines) {
            for (int i = 0; i < lineCount; i++) CsvFreeLine(&lines[i]);
            free(lines);
        }
        MessageBoxW(hwnd,
                    L"CSV 文件无效。\n\n"
                    L"要求：首行为表头，列顺序固定为：\n"
                    L"id,title,plain_text,tags,created,modified,marked,encrypted,read_only\n\n"
                    L"编码 UTF-8，分隔符逗号，字段引号双引号。",
                    L"导入错误", MB_ICONERROR);
        return;
    }
    if (lineCount < 2) {
        for (int i = 0; i < lineCount; i++) CsvFreeLine(&lines[i]);
        free(lines);
        MessageBoxW(hwnd, L"CSV 文件只有表头，没有数据行，无需导入。",
                    L"导入 CSV", MB_ICONINFORMATION);
        return;
    }

    int dataRows = lineCount - 1;
    int truncatedRows = 0;
    if (dataRows > CSV_MAX_ROWS) {
        truncatedRows = dataRows - CSV_MAX_ROWS;
        dataRows = CSV_MAX_ROWS;
    }

    CsvRow *rows = (CsvRow*)calloc((size_t)dataRows, sizeof(CsvRow));
    if (!rows) {
        for (int i = 0; i < lineCount; i++) CsvFreeLine(&lines[i]);
        free(lines);
        MessageBoxW(hwnd, L"内存不足，无法导入。", L"错误", MB_ICONERROR);
        return;
    }

    int rowCount = 0;
    int parseErrors = 0;
    int timeWarnings = 0;
    for (int i = 1; i <= dataRows; i++) {
        CsvRow row;
        if (CsvBuildRow(&lines[i], &row, &timeWarnings)) {
            rows[rowCount++] = row;
        } else {
            parseErrors++;
        }
    }
    for (int i = 0; i < lineCount; i++) CsvFreeLine(&lines[i]);
    free(lines);

    // ① CSV 内部同标题合并：源库导出的多条同标题笔记（内容各不相同）
    // 必须先在文件内合并为一条（内容追加、标签并集、时间取早/晚、置顶
    // 取 OR），否则只保留第一条会导致其余记录的内容直接丢失
    int dupCount = 0;
    if (rowCount > 1) {
        CsvDedupEntry *dedup = (CsvDedupEntry*)malloc((size_t)rowCount * sizeof(CsvDedupEntry));
        if (dedup) {
            for (int i = 0; i < rowCount; i++) {
                dedup[i].origIndex = i;
                dedup[i].row = &rows[i];
            }
            qsort(dedup, (size_t)rowCount, sizeof(CsvDedupEntry), CsvDedupCompare);
            CsvRow *keep = dedup[0].row;
            for (int i = 1; i < rowCount; i++) {
                CsvRow *cur = dedup[i].row;
                if (strcmp(cur->title, keep->title) != 0) {
                    keep = cur;
                    continue;
                }
                if (keep->encrypted && !cur->encrypted) {
                    // 保留行加密（plain 是占位符）没有可合并的内容，
                    // 改由首条明文行接替为合并目标
                    keep = cur;
                    continue;
                }
                cur->action = CSV_ACTION_DUP;
                dupCount++;
                if (!keep->encrypted && !cur->encrypted)
                    CsvMergeDupRow(keep, cur);
            }
            free(dedup);
        }
    }

    // ② 与 DB 匹配（DB 侧 title 同样规范化，避免单侧规范化导致重复导入）
    int dbCount = 0;
    CsvDbEntry *dbEntries = NULL;
    {
        sqlite3_stmt *stmt = NULL;
        if (sqlite3_prepare_v2(g_db,
            "SELECT id, title, encrypted, read_only FROM notes;",
            -1, &stmt, NULL) == SQLITE_OK) {
            int cap = 0;
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                if (dbCount == cap) {
                    int newCap = cap ? cap * 2 : 256;
                    CsvDbEntry *grown = (CsvDbEntry*)realloc(
                        dbEntries, (size_t)newCap * sizeof(CsvDbEntry));
                    if (!grown) break;
                    dbEntries = grown;
                    cap = newCap;
                }
                const char *title = (const char*)sqlite3_column_text(stmt, 1);
                char *norm = NormalizeTitleUtf8(title ? title : "");
                if (!norm) continue;
                dbEntries[dbCount].id = sqlite3_column_int(stmt, 0);
                dbEntries[dbCount].encrypted = sqlite3_column_int(stmt, 2);
                dbEntries[dbCount].readOnly = sqlite3_column_int(stmt, 3);
                dbEntries[dbCount].normTitle = norm;
                dbCount++;
            }
            sqlite3_finalize(stmt);
        }
        if (dbCount > 1)
            qsort(dbEntries, (size_t)dbCount, sizeof(CsvDbEntry), CsvDbEntryCompare);
    }

    int insCount = 0, mergeCount = 0, encCount = 0, roCount = 0;
    for (int i = 0; i < rowCount; i++) {
        if (rows[i].action != CSV_ACTION_INSERT) continue;
        // CSV 不携带密文与密码哈希，加密行导入只会生成内容为 "[已加密]" 的
        // 明文假笔记，直接跳过
        if (rows[i].encrypted) {
            rows[i].action = CSV_ACTION_ENC;
            encCount++;
            continue;
        }
        CsvDbEntry key;
        key.normTitle = rows[i].title;
        key.id = 0;
        CsvDbEntry *hit = (CsvDbEntry*)bsearch(&key, dbEntries, (size_t)dbCount,
                                               sizeof(CsvDbEntry), CsvDbEntryCompareTitle);
        if (!hit) {
            insCount++;
            continue;
        }
        while (hit > dbEntries &&
               strcmp(hit[-1].normTitle, hit->normTitle) == 0) {
            hit--;
        }
        if (hit->encrypted) {
            rows[i].action = CSV_ACTION_ENC;
            encCount++;
        } else if (hit->readOnly) {
            rows[i].action = CSV_ACTION_RO;
            roCount++;
        } else {
            rows[i].action = CSV_ACTION_MERGE;
            rows[i].dbId = hit->id;
            mergeCount++;
        }
    }

    // 预览确认
    {
        WCHAR preview[1024];
        int off = swprintf_s(preview, _countof(preview),
            L"CSV 文件解析结果：\n"
            L"  有效记录 %d 条\n"
            L"  预计新增 %d 条\n"
            L"  预计合并 %d 条\n"
            L"  跳过 %d 条（文件内同标题已并入 %d、加密 %d、只读 %d）\n",
            rowCount, insCount, mergeCount,
            dupCount + encCount + roCount, dupCount, encCount, roCount);
        if (truncatedRows > 0 && off > 0 && off < (int)_countof(preview)) {
            off += swprintf_s(preview + off, _countof(preview) - off,
                L"  超过最大行数限制，已忽略后续 %d 条\n", truncatedRows);
        }
        if (parseErrors > 0 && off > 0 && off < (int)_countof(preview)) {
            off += swprintf_s(preview + off, _countof(preview) - off,
                L"  格式异常忽略 %d 条\n", parseErrors);
        }
        if (timeWarnings > 0 && off > 0 && off < (int)_countof(preview)) {
            off += swprintf_s(preview + off, _countof(preview) - off,
                L"  时间字段非法 %d 处（已按当前时间处理）\n", timeWarnings);
        }
        if (off > 0 && off < (int)_countof(preview)) {
            swprintf_s(preview + off, _countof(preview) - off,
                L"\n合并策略：内容追加、标签并集、创建时间取早、修改时间取晚。\n"
                L"内容完全相同或重复导入时不重复追加。\n"
                L"是否继续导入？");
        }
        if (MessageBoxW(hwnd, preview, L"导入 CSV",
                        MB_OKCANCEL | MB_ICONQUESTION) != IDOK) {
            goto csv_import_cleanup;
        }
    }

    // 执行导入
    {
        BOOL txnOk = (sqlite3_exec(g_db, "BEGIN TRANSACTION;", NULL, NULL, NULL) == SQLITE_OK);
        int doneIns = 0, doneMerge = 0, sameCnt = 0, cleanCnt = 0, fmtReset = 0;
        BOOL execFailed = !txnOk;

        for (int i = 0; i < rowCount && !execFailed; i++) {
            CsvRow *row = &rows[i];
            if (row->action == CSV_ACTION_INSERT) {
                char *content = ConvertPlainToRtf(row->plain);
                if (!content) { execFailed = TRUE; break; }
                const char *insertSql =
                    "INSERT INTO notes "
                    "(title, content, plain_text, created, modified, marked, "
                    "encrypted, read_only) VALUES (?, ?, ?, ?, ?, ?, 0, ?);";
                sqlite3_stmt *insStmt = NULL;
                if (sqlite3_prepare_v2(g_db, insertSql, -1, &insStmt, NULL) != SQLITE_OK) {
                    free(content);
                    execFailed = TRUE;
                    break;
                }
                sqlite3_bind_text(insStmt, 1, row->title, -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(insStmt, 2, content, -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(insStmt, 3, row->plain, -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(insStmt, 4, row->created, -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(insStmt, 5, row->modified, -1, SQLITE_TRANSIENT);
                sqlite3_bind_int(insStmt, 6, row->marked);
                sqlite3_bind_int(insStmt, 7, row->readOnly);
                if (sqlite3_step(insStmt) == SQLITE_DONE) {
                    int newId = (int)sqlite3_last_insert_rowid(g_db);
                    CsvInsertTagsForNote(newId, row->tags);
                    doneIns++;
                } else {
                    execFailed = TRUE;
                }
                sqlite3_finalize(insStmt);
                free(content);
            } else if (row->action == CSV_ACTION_MERGE) {
                sqlite3_stmt *selStmt = NULL;
                if (sqlite3_prepare_v2(g_db,
                    "SELECT content, plain_text, created, modified, marked "
                    "FROM notes WHERE id = ?;",
                    -1, &selStmt, NULL) != SQLITE_OK) {
                    execFailed = TRUE;
                    break;
                }
                sqlite3_bind_int(selStmt, 1, row->dbId);
                if (sqlite3_step(selStmt) != SQLITE_ROW) {
                    sqlite3_finalize(selStmt);
                    execFailed = TRUE;
                    break;
                }
                const char *oldContent = (const char*)sqlite3_column_text(selStmt, 0);
                const char *oldPlain = (const char*)sqlite3_column_text(selStmt, 1);
                const char *oldCreated = (const char*)sqlite3_column_text(selStmt, 2);
                const char *oldModified = (const char*)sqlite3_column_text(selStmt, 3);
                int oldMarked = sqlite3_column_int(selStmt, 4);

                char *oldPlainFallback = NULL;
                const char *oldPlainSafe = (oldPlain && oldPlain[0]) ? oldPlain : "";
                if (!oldPlainSafe[0]) {
                    // plain_text 为 NULL/空（旧库未回填）时从 RTF 提取，避免旧内容搜索索引丢失
                    oldPlainFallback = RtfToPlainTextUTF8(oldContent ? oldContent : "");
                    oldPlainSafe = oldPlainFallback ? oldPlainFallback : "";
                }
                // 库内 plain 换行可能是 \r\n（编辑器保存），CSV 行统一为 \n；
                // 不归一会导致幂等判断失配、重复追加
                char *oldPlainNorm = _strdup(oldPlainSafe);
                if (!oldPlainNorm) {
                    free(oldPlainFallback);
                    sqlite3_finalize(selStmt);
                    execFailed = TRUE;
                    break;
                }
                XmlNormalizePlainNewlines(oldPlainNorm);
                size_t oldLen = strlen(oldPlainNorm);
                size_t plainLen = strlen(row->plain);

                // 重复导入幂等：内容与库内完全相同，或库内已含此前合并过的
                // 相同内容段（"\n---\n" + 本次内容）→ 不再重复追加
                BOOL identical = (strcmp(oldPlainNorm, row->plain) == 0);
                if (!identical && plainLen > 0 && oldLen >= plainLen + 5) {
                    char *mergedSig = (char*)malloc(plainLen + 6);
                    if (mergedSig) {
                        sprintf_s(mergedSig, plainLen + 6, "\n---\n%s", row->plain);
                        if (strstr(oldPlainNorm, mergedSig)) identical = TRUE;
                        free(mergedSig);
                    }
                }

                char *newPlain = NULL;
                char *newContent = NULL;
                if (identical || plainLen == 0) {
                    // 内容相同（或导入内容为空）：保留原内容，仅继续合并标签/时间/置顶
                    newPlain = _strdup(oldPlainNorm);
                } else if (oldLen == 0) {
                    newPlain = _strdup(row->plain);
                } else {
                    size_t newLen = oldLen + 5 + plainLen;
                    newPlain = (char*)malloc(newLen + 1);
                    if (newPlain) {
                        sprintf_s(newPlain, newLen + 1, "%s\n---\n%s",
                                  oldPlainNorm, row->plain);
                    }
                }

                // 历史重复段收缩：把此前重复导入累积的相同内容段压缩回一份
                int qCnt = 0, pCnt = 0;
                BOOL tpDedup = FALSE;
                if (newPlain && identical && plainLen > 0) {
                    size_t pLen = plainLen + 5;
                    char *patP = (char*)malloc(pLen + 1);
                    char *segQ = (char*)malloc(plainLen + pLen + 1);
                    if (patP && segQ) {
                        sprintf_s(patP, pLen + 1, "\n---\n%s", row->plain);
                        sprintf_s(segQ, plainLen + pLen + 1, "%s%s",
                                  row->plain, patP);
                        // 相同段两两相邻（段+\n---\n+段）→ 保留一份
                        for (;;) {
                            char *q = strstr(newPlain, segQ);
                            if (!q) break;
                            size_t tail = strlen(q + plainLen + pLen);
                            memmove(q + plainLen, q + plainLen + pLen, tail + 1);
                            qCnt++;
                        }
                        // 多余的 "\n---\n"+段 → 只留一份
                        for (;;) {
                            char *first = strstr(newPlain, patP);
                            char *second = first ? strstr(first + 1, patP) : NULL;
                            if (!second) break;
                            size_t tail = strlen(second + pLen);
                            memmove(second, second + pLen, tail + 1);
                            pCnt++;
                        }
                        // 末尾若还剩一份导入段，且笔记原文 == 导入内容去掉
                        // 标题行前缀（如 "CCAR25.1723\n\n"）→ 视为同一段，整体去重
                        size_t nowLen = strlen(newPlain);
                        if (nowLen >= pLen &&
                            memcmp(newPlain + nowLen - pLen, patP, pLen) == 0) {
                            size_t bodyLen = nowLen - pLen;
                            size_t titleLen = strlen(row->title);
                            size_t skip = titleLen + 2;
                            if (plainLen >= skip &&
                                strncmp(row->plain, row->title, titleLen) == 0 &&
                                row->plain[titleLen] == '\n' &&
                                row->plain[titleLen + 1] == '\n') {
                                const char *sBody = row->plain + skip;
                                size_t sBodyLen = plainLen - skip;
                                while (sBodyLen > 0 && sBody[sBodyLen - 1] == '\n')
                                    sBodyLen--;
                                if (bodyLen == sBodyLen &&
                                    memcmp(newPlain, sBody, bodyLen) == 0) {
                                    newPlain[bodyLen] = 0;
                                    tpDedup = TRUE;
                                }
                            }
                        }
                    }
                    free(patP);
                    free(segQ);
                }
                int removed = qCnt + pCnt + (tpDedup ? 1 : 0);
                if (removed > 0) cleanCnt += removed;

                // RTF 侧同构收缩：按 RtfAppendPlainText 的追加结构
                // （\par\r\n---\par\r\n + 转义文本）删除相同段，保留原格式。
                // 只有与 plain 侧删除数量完全一致才采用，否则回退重建。
                char *rtfClean = NULL;
                if (removed > 0 && oldContent && oldContent[0] &&
                    strncmp(oldContent, "{\\rtf", 5) == 0) {
                    char *escSeg = CsvEscapeRtfText(row->plain);
                    if (escSeg) {
                        static const char *sepR = "\\par\r\n---\\par\r\n";
                        size_t escLen = strlen(escSeg);
                        size_t chunkLen = strlen(sepR) + escLen;
                        char *chunk = (char*)malloc(chunkLen + 1);
                        char *segQR = (char*)malloc(escLen + chunkLen + 1);
                        char *buf = (chunk && segQR) ? _strdup(oldContent) : NULL;
                        if (chunk && segQR && buf) {
                            sprintf_s(chunk, chunkLen + 1, "%s%s", sepR, escSeg);
                            sprintf_s(segQR, escLen + chunkLen + 1, "%s%s",
                                      escSeg, chunk);
                            int rQ = 0, rP = 0;
                            BOOL rTp = FALSE;
                            for (;;) {
                                char *q = strstr(buf, segQR);
                                if (!q) break;
                                size_t tail = strlen(q + escLen + chunkLen);
                                memmove(q + escLen, q + escLen + chunkLen, tail + 1);
                                rQ++;
                            }
                            for (;;) {
                                char *first = strstr(buf, chunk);
                                char *second = first ? strstr(first + 1, chunk) : NULL;
                                if (!second) break;
                                size_t tail = strlen(second + chunkLen);
                                memmove(second, second + chunkLen, tail + 1);
                                rP++;
                            }
                            if (tpDedup) {
                                size_t rl = strlen(buf);
                                if (rl > chunkLen && buf[rl - 1] == '}' &&
                                    memcmp(buf + rl - 1 - chunkLen, chunk, chunkLen) == 0) {
                                    buf[rl - 1 - chunkLen] = '}';
                                    buf[rl - chunkLen] = 0;
                                    rTp = TRUE;
                                }
                            }
                            if (rQ == qCnt && rP == pCnt &&
                                (!tpDedup || rTp) && buf[0]) {
                                rtfClean = buf;
                                buf = NULL;
                            }
                        }
                        free(buf);
                        free(chunk);
                        free(segQR);
                        free(escSeg);
                    }
                }

                if (newPlain) {
                    if (!identical && plainLen > 0 && oldLen > 0) {
                        newContent = RtfAppendPlainText(
                            oldContent ? oldContent : "", row->plain);
                    } else if (rtfClean) {
                        newContent = rtfClean;
                        rtfClean = NULL;
                    } else if ((identical || plainLen == 0) &&
                               oldContent && oldContent[0] && removed == 0) {
                        // 仅内容确实未变时才沿用原 RTF；若库内 plain 为空而
                        // RTF 非空（如空白模板），保留旧 RTF 会让导入内容不可见
                        newContent = _strdup(oldContent);
                    }
                    if (!newContent) {
                        if (removed > 0 && oldContent && oldContent[0]) fmtReset++;
                        newContent = ConvertPlainToRtf(newPlain);
                    }
                }
                free(rtfClean);
                if (!newPlain || !newContent) {
                    free(newPlain);
                    free(newContent);
                    free(oldPlainFallback);
                    free(oldPlainNorm);
                    sqlite3_finalize(selStmt);
                    execFailed = TRUE;
                    break;
                }

                char newCreated[20], newModified[20];
                // 库内时间戳长度未受控（XML 导入原样入库），超长值若直接
                // strcpy_s 到 20 字节缓冲会触发 CRT 崩溃 → 先做长度守卫
                const char *srcCreated =
                    (oldCreated && oldCreated[0] &&
                     strlen(oldCreated) < sizeof(newCreated) &&
                     strcmp(oldCreated, row->created) <= 0)
                        ? oldCreated : row->created;
                const char *srcModified =
                    (oldModified && oldModified[0] &&
                     strlen(oldModified) < sizeof(newModified) &&
                     strcmp(oldModified, row->modified) >= 0)
                        ? oldModified : row->modified;
                strcpy_s(newCreated, _countof(newCreated), srcCreated);
                strcpy_s(newModified, _countof(newModified), srcModified);
                int newMarked = oldMarked || row->marked;

                const char *updateSql =
                    "UPDATE notes SET content = ?, plain_text = ?, created = ?, "
                    "modified = ?, marked = ? WHERE id = ?;";
                sqlite3_stmt *updStmt = NULL;
                if (sqlite3_prepare_v2(g_db, updateSql, -1, &updStmt, NULL) == SQLITE_OK) {
                    sqlite3_bind_text(updStmt, 1, newContent, -1, SQLITE_TRANSIENT);
                    sqlite3_bind_text(updStmt, 2, newPlain, -1, SQLITE_TRANSIENT);
                    sqlite3_bind_text(updStmt, 3, newCreated, -1, SQLITE_TRANSIENT);
                    sqlite3_bind_text(updStmt, 4, newModified, -1, SQLITE_TRANSIENT);
                    sqlite3_bind_int(updStmt, 5, newMarked);
                    sqlite3_bind_int(updStmt, 6, row->dbId);
                    if (sqlite3_step(updStmt) == SQLITE_DONE) {
                        CsvInsertTagsForNote(row->dbId, row->tags);
                        doneMerge++;
                        if (identical) sameCnt++;
                    } else {
                        execFailed = TRUE;
                    }
                    sqlite3_finalize(updStmt);
                } else {
                    execFailed = TRUE;
                }

                free(newPlain);
                free(newContent);
                free(oldPlainFallback);
                free(oldPlainNorm);
                sqlite3_finalize(selStmt);
            }
        }

        WCHAR msg[512];
        if (execFailed) {
            if (txnOk)
                sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
            swprintf_s(msg, _countof(msg),
                L"导入失败：数据库写入出错，所有更改已回滚。\n已处理新增 %d 条、合并 %d 条。",
                doneIns, doneMerge);
            MessageBoxW(hwnd, msg, L"导入失败", MB_ICONERROR);
            UpdateStatusBar(L"CSV 导入失败");
        } else {
            if (sqlite3_exec(g_db, "COMMIT;", NULL, NULL, NULL) != SQLITE_OK) {
                sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
                MessageBoxW(hwnd,
                    L"导入失败：无法提交数据库事务，所有更改已回滚。",
                    L"导入失败", MB_ICONERROR);
                UpdateStatusBar(L"CSV 导入失败");
            } else {
                swprintf_s(msg, _countof(msg),
                    L"导入完成：新增 %d 条，合并 %d 条（其中内容相同未重复追加 %d 条），跳过 %d 条\n"
                    L"（加密 %d、只读 %d、文件内重复 %d）%ls%ls",
                    doneIns, doneMerge, sameCnt,
                    dupCount + encCount + roCount, encCount, roCount, dupCount,
                    cleanCnt > 0 ? L"\n并自动清理历史重复内容段。" : L"",
                    fmtReset > 0 ? L"\n其中部分清理无法保留原格式，已重置为默认。" : L"");
                MessageBoxW(hwnd, msg, L"导入完成", MB_ICONINFORMATION);
                UpdateStatusBar(msg);
            }
        }

        if (doneIns > 0 || doneMerge > 0) {
            WCHAR keyword[SEARCH_KEYWORD_MAX] = L"", tagFilter[128] = L"所有笔记";
            GetWindowTextW(g_hSearch, keyword, SEARCH_KEYWORD_MAX);
            if (GetWindowTextLengthW(g_hTagFilter) > 0) {
                GetWindowTextW(g_hTagFilter, tagFilter, 128);
            } else {
                wcscpy(tagFilter, L"所有笔记");
            }
            RefreshNoteList(keyword, tagFilter);
        }
    }

csv_import_cleanup:
    for (int i = 0; i < rowCount; i++) CsvFreeRow(&rows[i]);
    free(rows);
    for (int i = 0; i < dbCount; i++) free(dbEntries[i].normTitle);
    free(dbEntries);
}

// ==================== UTF-8 转换函数 ====================
void UTF8ToWide(const char *utf8, WCHAR *wide, int wideSize) {
    if (!utf8 || !wide || wideSize <= 0) return;
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide, wideSize);
    if (len == 0) wide[0] = 0;
}

char* WideToUTF8(const WCHAR *wide) {
    if (!wide) return NULL;
    int len = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    if (len == 0) return NULL;
    char *utf8 = (char*)malloc((size_t)len);
    if (!utf8) return NULL;
    int written = WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8, len, NULL, NULL);
    if (written == 0) {
        free(utf8);
        return NULL;
    }
    return utf8;
}

// ==================== RTF 安全追加宏 ====================

#define APPEND_RTF(buf, bufSize, written, ...) do { \
    if ((written) >= (bufSize)) goto rtf_append_failed; \
    int _n = _snprintf_s((buf) + (written), (bufSize) - (written), \
                         _TRUNCATE, __VA_ARGS__); \
    if (_n < 0) goto rtf_append_failed; \
    (written) += (size_t)_n; \
} while(0)

// ==================== 纯文本转 RTF（安全版） ====================
char* ConvertPlainToRtf(const char *plainText) {
    if (!plainText) return _strdup("");

    size_t textLen = strlen(plainText);
    if (textLen > (SIZE_MAX - 2048) / 8) {
        return _strdup("");
    }
    size_t maxRtfSize = textLen * 8 + 2048;
    char *rtf = (char*)malloc(maxRtfSize);
    if (!rtf) return _strdup("");

    size_t w = 0;

    APPEND_RTF(rtf, maxRtfSize, w, "{\\rtf1\\ansi\\ansicpg65001\\deff0");
    APPEND_RTF(rtf, maxRtfSize, w, "{\\fonttbl{\\f0\\fnil\\fcharset134 Microsoft YaHei;}}");
    APPEND_RTF(rtf, maxRtfSize, w, "{\\*\\generator SnowLite;}");
    APPEND_RTF(rtf, maxRtfSize, w,
               "\\viewkind4\\uc1\\pard\\lang2052\\f0\\fs%d ",
               DEFAULT_EDIT_FONT_HALF_POINTS);

    const unsigned char *c = (const unsigned char*)plainText;
    const unsigned char *end = c + textLen;

    while (c < end) {
        if (w >= maxRtfSize - 16) break;

        unsigned char ch = *c;

        if (ch == '\\') {
            APPEND_RTF(rtf, maxRtfSize, w, "\\\\");
        } else if (ch == '{') {
            APPEND_RTF(rtf, maxRtfSize, w, "\\{");
        } else if (ch == '}') {
            APPEND_RTF(rtf, maxRtfSize, w, "\\}");
        } else if (ch == '\n') {
            APPEND_RTF(rtf, maxRtfSize, w, "\\par\r\n");
        } else if (ch == '\r') {
            /* 跳过 \r，避免与 \n 重复产生空行 */
        } else if (ch == '\t') {
            APPEND_RTF(rtf, maxRtfSize, w, "\\tab ");
        } else if (ch < 0x20) {
            APPEND_RTF(rtf, maxRtfSize, w, "\\'%02x", ch);
        } else if (ch < 0x80) {
            if (w + 1 < maxRtfSize) rtf[w++] = (char)ch;
        } else {
            unsigned int codepoint = 0;
            int need = 1;

            if      ((ch & 0xE0) == 0xC0) need = 2;
            else if ((ch & 0xF0) == 0xE0) need = 3;
            else if ((ch & 0xF8) == 0xF0) need = 4;

            if (c + need > end) {
                if (w + 1 < maxRtfSize) rtf[w++] = '?';
                break;
            }

            BOOL validContinuation = TRUE;
            if (need >= 2) {
                for (int i = 1; i < need; i++) {
                    if ((c[i] & 0xC0) != 0x80) {
                        validContinuation = FALSE;
                        break;
                    }
                }
            }
            if (!validContinuation) {
                if (w + 1 < maxRtfSize) rtf[w++] = '?';
                c++;
                continue;
            }

            if (need == 2) {
                codepoint = ((ch & 0x1F) << 6) | (c[1] & 0x3F);
                c += 1;
            } else if (need == 3) {
                codepoint = ((ch & 0x0F) << 12) | ((c[1] & 0x3F) << 6) | (c[2] & 0x3F);
                c += 2;
            } else if (need == 4) {
                codepoint = ((ch & 0x07) << 18) | ((c[1] & 0x3F) << 12) | ((c[2] & 0x3F) << 6) | (c[3] & 0x3F);
                c += 3;
            } else {
                if (w + 1 < maxRtfSize) rtf[w++] = '?';
                c++;
                continue;
            }

            if (codepoint > 0xFFFF) {
                int high = 0xD800 + (int)((codepoint - 0x10000) >> 10);
                int low  = 0xDC00 + (int)((codepoint - 0x10000) & 0x3FF);
                APPEND_RTF(rtf, maxRtfSize, w, "\\u%d?\\u%d?",
                    (int)(SHORT)high, (int)(SHORT)low);
            } else {
                APPEND_RTF(rtf, maxRtfSize, w, "\\u%d?", (int)(SHORT)codepoint);
            }
        }
        c++;
    }

    APPEND_RTF(rtf, maxRtfSize, w, "}");
    if (w < maxRtfSize) rtf[w] = 0;
    else rtf[maxRtfSize - 1] = 0;
    #undef APPEND_RTF
    return rtf;

rtf_append_failed:
    free(rtf);
    return _strdup("");
}

static BOOL IsHexCharA(char c) {
    return (c >= '0' && c <= '9') ||
           (c >= 'a' && c <= 'f') ||
           (c >= 'A' && c <= 'F');
}

static DWORD EstimateDibImageBytes(LONG width, LONG height, WORD bitCount, DWORD sizeImage) {
    ULONGLONG stride;
    ULONGLONG bytes;

    if (sizeImage > 0) return sizeImage;
    if (width <= 0) return 0;
    if (height < 0) height = -height;
    if (bitCount == 0) bitCount = 32;

    stride = ((((ULONGLONG)width * bitCount) + 31) / 32) * 4;
    bytes = stride * (ULONGLONG)height;
    return bytes > 0xFFFFFFFFULL ? 0xFFFFFFFFUL : (DWORD)bytes;
}

static BOOL BufferContainsA(const char *data, SIZE_T dataLen, const char *needle) {
    SIZE_T needleLen;
    SIZE_T i;
    if (!data || !needle) return FALSE;
    needleLen = strlen(needle);
    if (needleLen == 0 || dataLen < needleLen) return FALSE;
    for (i = 0; i + needleLen <= dataLen; i++) {
        if (memcmp(data + i, needle, needleLen) == 0) return TRUE;
    }
    return FALSE;
}

static BOOL RtfImagePayloadExceedsLimit(const char *controlStart, const char *controlWord,
                                        size_t limitBytes, size_t *maxBytes) {
    const char *p = controlStart + strlen(controlWord);
    const char *endBound = controlStart + strlen(controlStart);
    int nestedDepth = 0;
    size_t hexDigits = 0;

    while (p < endBound && *p) {
        if (*p == '\\') {
            p++;
            if (p < endBound && *p == '\'' && p + 2 < endBound &&
                IsHexCharA(p[1]) && IsHexCharA(p[2])) {
                p += 3;
                continue;
            }
            const char *wordStart = p;
            while (p < endBound && ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z'))) p++;
            const char *wordEnd = p;
            if (wordEnd - wordStart == 4 && strncmp(wordStart, "pict", 4) == 0) break;
            if (wordEnd - wordStart == 7 && strncmp(wordStart, "objdata", 7) == 0) break;
            BOOL negativeLength = FALSE;
            if (p < endBound && *p == '-') {
                negativeLength = TRUE;
                p++;
            }
            const char *numStart = p;
            while (p < endBound && *p >= '0' && *p <= '9') p++;
            const char *numEnd = p;
            if (p < endBound && *p == ' ') p++;

            if (wordEnd - wordStart == 3 && wordStart[0] == 'b' && wordStart[1] == 'i' && wordStart[2] == 'n') {
                size_t binLen = 0;
                if (negativeLength || numStart == numEnd) {
                    size_t unsafeBytes = (limitBytes < SIZE_MAX) ? limitBytes + 1 : limitBytes;
                    if (maxBytes && unsafeBytes > *maxBytes) *maxBytes = unsafeBytes;
                    return TRUE;
                }
                for (const char *q = numStart; q < numEnd; q++) {
                    size_t digit = (size_t)(*q - '0');
                    if (binLen > (SIZE_MAX - digit) / 10) {
                        size_t unsafeBytes = (limitBytes < SIZE_MAX) ? limitBytes + 1 : limitBytes;
                        if (maxBytes && unsafeBytes > *maxBytes) *maxBytes = unsafeBytes;
                        return TRUE;
                    }
                    binLen = binLen * 10 + digit;
                    if (binLen > limitBytes) {
                        if (maxBytes && binLen > *maxBytes) *maxBytes = binLen;
                        return TRUE;
                    }
                }
                if (binLen > 0) {
                    if (maxBytes && binLen > *maxBytes) {
                        *maxBytes = binLen;
                    }
                    if (binLen > (size_t)(endBound - p)) {
                        size_t unsafeBytes = (limitBytes < SIZE_MAX) ? limitBytes + 1 : limitBytes;
                        if (maxBytes && unsafeBytes > *maxBytes) *maxBytes = unsafeBytes;
                        return TRUE;
                    }
                    p += binLen;
                }
            }
            continue;
        }

        if (*p == '{') {
            nestedDepth++;
            p++;
            continue;
        }

        if (*p == '}') {
            if (nestedDepth == 0) break;
            nestedDepth--;
            p++;
            continue;
        }

        if (IsHexCharA(*p)) {
            hexDigits++;
            if (maxBytes && hexDigits / 2 > *maxBytes) {
                *maxBytes = hexDigits / 2;
            }
            if (hexDigits / 2 > limitBytes) return TRUE;
        }
        p++;
    }

    if (maxBytes && hexDigits / 2 > *maxBytes) {
        *maxBytes = hexDigits / 2;
    }
    return FALSE;
}

static HWND CreateHiddenRtfExtractor(void) {
    HWND hEdit = CreateWindowExW(
        0, MSFTEDIT_CLASS, L"",
        WS_CHILD | ES_MULTILINE | ES_READONLY,
        0, 0, 0, 0, HWND_MESSAGE, NULL, GetModuleHandleW(NULL), NULL);
    if (!hEdit) {
        hEdit = CreateWindowExW(
            0, L"RichEdit20W", L"",
            WS_CHILD | ES_MULTILINE | ES_READONLY,
            0, 0, 0, 0, HWND_MESSAGE, NULL, GetModuleHandleW(NULL), NULL);
    }
    return hEdit;
}

// 从纯文本中删除 RichEdit 域指令文本（内部链接 HYPERLINK "snowlite://..."），
// 并清理域分隔专用字符（U+FDD0..U+FDEF / U+FFFE / U+FFFF），避免其进入
// plain_text、CSV 导出与全文搜索索引
static void StripHyperlinkFieldText(WCHAR *text) {
    static const WCHAR marker[] = L"HYPERLINK \"";
    const int markerLen = 11;  /* 含开引号，闭合引号需从其后开始找 */
    WCHAR *write = text, *read = text;
    while (*read) {
        WCHAR *hit = wcsstr(read, marker);
        /* 仅剥离本程序生成的 snowlite:// 域指令；
           正文里字面写出的 HYPERLINK "xxx" 属于用户内容，必须原样保留 */
        while (hit && wcsncmp(hit + markerLen, L"snowlite://", 11) != 0) {
            hit = wcsstr(hit + 1, marker);
        }
        if (!hit) {
            while (*read) {
                if (*read >= 0xFDD0 && *read <= 0xFDEF) { read++; continue; }
                if (*read == 0xFFFE || *read == 0xFFFF) { read++; continue; }
                *write++ = *read++;
            }
            break;
        }
        while (read < hit) {
            if (*read >= 0xFDD0 && *read <= 0xFDEF) { read++; continue; }
            if (*read == 0xFFFE || *read == 0xFFFF) { read++; continue; }
            *write++ = *read++;
        }
        if (write > text && write[-1] == L' ') write--;
        WCHAR *close = wcschr(hit + markerLen, L'"');
        if (!close) {
            *write = 0;
            return;
        }
        read = close + 1;
    }
    *write = 0;
}

char* RtfToPlainTextUTF8(const char *rtf) {
    if (!rtf) return _strdup("");
    if (strstr(rtf, "{\\rtf") == NULL) return _strdup(rtf);

    HWND hEdit = CreateHiddenRtfExtractor();
    if (!hEdit) return NULL;

    SendMessage(hEdit, EM_EXLIMITTEXT, 0, 0x7FFFFFFE);

    RtfInBuffer in = {0};
    EDITSTREAM es = {0};
    in.data = rtf;
    in.len = strlen(rtf);
    es.dwCookie = (DWORD_PTR)&in;
    es.pfnCallback = EditStreamInCallback;
    SendMessage(hEdit, EM_STREAMIN, SF_RTF, (LPARAM)&es);

    if (es.dwError != 0 || in.pos != in.len) {
        DestroyWindow(hEdit);
        return NULL;
    }

    int textLen = GetWindowTextLengthW(hEdit);
    if (textLen < 0 ||
        (size_t)textLen > (SIZE_MAX / sizeof(WCHAR)) - 1) {
        DestroyWindow(hEdit);
        return NULL;
    }

    WCHAR *plain = (WCHAR*)malloc(((size_t)textLen + 1) * sizeof(WCHAR));
    if (!plain) {
        DestroyWindow(hEdit);
        return NULL;
    }

    int copied = GetWindowTextW(hEdit, plain, textLen + 1);
    DestroyWindow(hEdit);
    if (copied < 0 || (copied == 0 && textLen != 0)) {
        free(plain);
        return NULL;
    }
    plain[copied] = 0;
    StripHyperlinkFieldText(plain);

    char *utf8 = WideToUTF8(plain);
    free(plain);
    return utf8;
}

// ==================== 内部链接功能（V2.2） ====================
// 选中文字 → 右键「建立内部链接」→ 输入目标笔记标题 → 生成 HYPERLINK 域；
// 点击链接文字（EN_LINK）按域指令中的标题精确查库并打开目标笔记。
// 链接以标准 RTF 域存储，随 content 字段持久，XML 导入导出无损。

#define INTLINK_SCHEME_LEN 11               /* L"snowlite://" 的字符数 */
#define FILELINK_SUBPREFIX L"file/"         /* 去掉 snowlite:// 后的本地附件链接前缀 */
#define FILELINK_SUBPREFIX_LEN 5            /* L"file/" 的字符数 */
#define ATTACH_MARK L"\x00BB "              /* 附件行首标记 "» " */

/* 附件相对路径 = 域指令里 snowlite://file/ 之后的部分：
       <文件名>  或  <一层子目录>/<文件名>
   分隔符固定为 '/'（不用 '\'：RTF 里反斜杠是转义符，写入/回读都要额外转义）。
   只允许一层子目录：更深的层级在 Win7（无 longPathAware）下极易撞 MAX_PATH，
   而且"显示名只是纯文件名"的规则会让同名文件越来越难区分。 */
#define ATTACH_REL_MAX_CCH  (MAX_PATH * 2)  /* 相对路径缓冲字符数 */
#define ATTACH_SEG_MAX_LEN  100             /* 目录名单段上限（字符） */
#define ATTACH_NAME_MAX_LEN 255             /* 文件名单段上限 = 文件系统单段上限 */
#define ATTACH_REL_MAX_LEN  (ATTACH_SEG_MAX_LEN + 1 + ATTACH_NAME_MAX_LEN)
#define ATTACH_PATH_SUFFIX_RESERVE 16      /* 留给 " (9999)" 与 ".blocked" 的余量 */
#define ATTACH_CAND_MAX     3               /* 打开时最多尝试的候选路径数 */
#define WM_ATTACH_DROP_PICK (WM_APP + 9)    /* OLE 拖放后异步弹目录选择框 */

#define WM_OPEN_INTLINK (WM_APP + 7)
#define WM_INTLINK_BACK (WM_APP + 8)
#define INTLINK_HISTORY_MAX 50

static WCHAR g_intLinkTarget[256] = L"";
static BOOL g_intLinkConfirmed = FALSE;
static WCHAR g_intLinkOpenTitle[256] = L"";
static int g_intLinkHistory[INTLINK_HISTORY_MAX];
static int g_intLinkHistoryCount = 0;

/* 追加一段 RTF 字面量。全程只用 *w 游标定位，绝不使用 strcat_s：
   strcat_s 从缓冲区开头扫描 '\0'，而调用方缓冲可能未初始化（malloc/realloc），
   一旦前面写入过未补终止符的内容就会追加到错误位置甚至整段丢失。
   每次写入后都补 '\0'，保证缓冲始终是合法 C 字符串。
   返回 FALSE 表示放不下而整体放弃（绝不截断），调用方必须据此判定失败。 */
static BOOL AppendRtfLit(char *buf, size_t cap, size_t *w, const char *lit) {
    if (!buf || !w || !lit || cap == 0) return FALSE;
    size_t n = strlen(lit);
    if (n >= cap || *w >= cap - n) return FALSE;   /* 放不下就整体放弃，不截断 */
    memcpy(buf + *w, lit, n);
    *w += n;
    buf[*w] = 0;
    return TRUE;
}

static BOOL AppendEscapedRtfW(char *buf, size_t cap, size_t *w, const WCHAR *text) {
    if (!buf || !w || !text || cap == 0) return FALSE;

    for (const WCHAR *p = text; *p; p++) {
        /* 单字符最坏展开为 "\u-32768?" = 9 字节，另留 1 字节给 '\0' */
        if (cap < 16 || *w > cap - 16) return FALSE;

        switch (*p) {
            case L'\\': if (!AppendRtfLit(buf, cap, w, "\\\\")) return FALSE;   break;
            case L'{':  if (!AppendRtfLit(buf, cap, w, "\\{")) return FALSE;    break;
            case L'}':  if (!AppendRtfLit(buf, cap, w, "\\}")) return FALSE;    break;
            case L'\n': if (!AppendRtfLit(buf, cap, w, "\\line ")) return FALSE; break;
            case L'\t': if (!AppendRtfLit(buf, cap, w, "\\tab ")) return FALSE;  break;
            default:
                if (*p < 0x20) {
                    char esc[8];
                    sprintf_s(esc, _countof(esc), "\\'%02x", (unsigned)*p);
                    if (!AppendRtfLit(buf, cap, w, esc)) return FALSE;
                } else if (*p < 0x80) {
                    /* 必须补 '\0'：后续转义分支依赖缓冲是合法 C 字符串 */
                    if (*w + 1 >= cap) return FALSE;
                    buf[(*w)++] = (char)*p;
                    buf[*w] = 0;
                } else {
                    char esc[16];
                    sprintf_s(esc, _countof(esc), "\\u%d?", (int)(SHORT)*p);
                    if (!AppendRtfLit(buf, cap, w, esc)) return FALSE;
                }
        }
    }
    return TRUE;
}

// 把当前选区替换为内部链接域（显示文字继承选区的字体/字号/粗斜体，
// 颜色固定 RGB(0,0,100)，无下划线）
static BOOL BuildIntLinkRtf(HWND hwndEdit, const WCHAR *targetTitle,
                            char **rtfOut) {
    CHARRANGE cr = {0, 0};
    SendMessageW(hwndEdit, EM_EXGETSEL, 0, (LPARAM)&cr);
    if (cr.cpMax - cr.cpMin <= 0) return FALSE;

    WCHAR *display = (WCHAR*)calloc(
        (size_t)(cr.cpMax - cr.cpMin) + 1, sizeof(WCHAR));
    if (!display) return FALSE;
    TEXTRANGEW tr;
    tr.chrg = cr;
    tr.lpstrText = display;
    int got = (int)SendMessageW(hwndEdit, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
    if (got <= 0) { free(display); return FALSE; }
    display[got] = 0;

    CHARFORMAT2W cf;
    ZeroMemory(&cf, sizeof(cf));
    cf.cbSize = sizeof(cf);
    SendMessageW(hwndEdit, EM_SETSEL, (WPARAM)cr.cpMin, (LPARAM)cr.cpMax);
    SendMessageW(hwndEdit, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);

    /* 容量按最坏展开计：U+8000 以上字符转义为 "\u-32768?" = 9 字节/字
       （旧版按 8 字节估算，选中约 800 字中文段落时守卫会静默放弃，
       生成缺尾 RTF 替换整个选区，选区尾部文字无声丢失）。
       固定字面量约 160 字节 + 字体名，留 1024 余量；任一步放不下即整体放弃。 */
    size_t cap = (size_t)(got + (int)wcslen(targetTitle)) * 9 + 1024;
    char *rtf = (char*)malloc(cap);
    if (!rtf) { free(display); return FALSE; }
    size_t w = 0;
    rtf[0] = 0;
    BOOL ok = TRUE;

    // \uc1 必须在 \u 转义前声明（补偿 1 字符），否则标题中文会乱码
    ok = ok && AppendRtfLit(rtf, cap, &w, "{\\rtf1\\ansi\\uc1{\\fonttbl{\\f0");
    if (cf.bCharSet) {
        char esc[32];
        sprintf_s(esc, _countof(esc), "\\fcharset%d", cf.bCharSet);
        ok = ok && AppendRtfLit(rtf, cap, &w, esc);
    }
    ok = ok && AppendRtfLit(rtf, cap, &w, " ");
    ok = ok && AppendEscapedRtfW(rtf, cap, &w, cf.szFaceName[0] ? cf.szFaceName : L"Microsoft YaHei");
    ok = ok && AppendRtfLit(rtf, cap, &w, ";}}{\\colortbl;\\red0\\green0\\blue100;}{\\field{\\*\\fldinst{ HYPERLINK \"snowlite://");
    ok = ok && AppendEscapedRtfW(rtf, cap, &w, targetTitle);
    ok = ok && AppendRtfLit(rtf, cap, &w, "\"}}{\\fldrslt{\\cf1");
    if (cf.dwEffects & CFE_BOLD) ok = ok && AppendRtfLit(rtf, cap, &w, "\\b");
    if (cf.dwEffects & CFE_ITALIC) ok = ok && AppendRtfLit(rtf, cap, &w, "\\i");
    if (cf.dwEffects & CFE_STRIKEOUT) ok = ok && AppendRtfLit(rtf, cap, &w, "\\strike");
    // cf.yHeight 单位是 twips（1/20 磅），\fs 单位是半磅，需除以 10
    if (cf.yHeight > 0) {
        char esc[32];
        sprintf_s(esc, _countof(esc), "\\fs%d", cf.yHeight / 10);
        ok = ok && AppendRtfLit(rtf, cap, &w, esc);
    }
    ok = ok && AppendRtfLit(rtf, cap, &w, " ");
    ok = ok && AppendEscapedRtfW(rtf, cap, &w, display);
    ok = ok && AppendRtfLit(rtf, cap, &w, "}}}");

    free(display);
    if (!ok) { free(rtf); return FALSE; }   /* 放弃整段，绝不替换选区 */
    *rtfOut = rtf;
    return TRUE;
}

#define ID_INTLINK_EDIT 1002

static LRESULT CALLBACK IntLinkPromptProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    (void)lParam;
    switch (msg) {
        case WM_CREATE: {
            HICON hIcon = LoadIconW(GetModuleHandle(NULL), MAKEINTRESOURCEW(100));
            if (hIcon) {
                SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hIcon);
                SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hIcon);
            }
            HWND hLabel = CreateWindowW(
                L"STATIC", L"请输入被链接笔记的标题：",
                WS_CHILD | WS_VISIBLE, DPIS(10), DPIS(10), DPIS(300), DPIS(20),
                hwnd, NULL, NULL, NULL);
            HWND hEdit = CreateWindowW(
                L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                DPIS(10), DPIS(35), DPIS(300), DPIS(24), hwnd, (HMENU)ID_INTLINK_EDIT, NULL, NULL);
            HWND hOk = CreateWindowW(
                L"BUTTON", L"确定", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | BS_DEFPUSHBUTTON,
                DPIS(80), DPIS(72), DPIS(80), DPIS(28), hwnd, (HMENU)IDOK, NULL, NULL);
            HWND hCancel = CreateWindowW(
                L"BUTTON", L"取消", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                DPIS(170), DPIS(72), DPIS(80), DPIS(28), hwnd, (HMENU)IDCANCEL, NULL, NULL);
            if (g_hFontMain) {
                SendMessage(hLabel, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessage(hEdit, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessage(hOk, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessage(hCancel, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
            }
            SendMessageW(hEdit, EM_SETLIMITTEXT, 255, 0);
            SetFocus(hEdit);
            return 0;
        }
        case WM_COMMAND: {
            if (LOWORD(wParam) == IDOK) {
                WCHAR buf[256];
                GetWindowTextW(GetDlgItem(hwnd, ID_INTLINK_EDIT), buf, 256);
                WCHAR *s = buf;
                while (*s == L' ' || *s == L'\t') s++;
                int len = wcslen(s);
                while (len > 0 && (s[len-1] == L' ' || s[len-1] == L'\t')) s[--len] = 0;
                if (len == 0) {
                    MessageBoxW(hwnd, L"请输入标题", L"提示", MB_OK | MB_ICONWARNING);
                    SetFocus(GetDlgItem(hwnd, ID_INTLINK_EDIT));
                    return TRUE;
                }
                if (wcschr(s, L'"') != NULL) {
                    MessageBoxW(hwnd, L"标题不能包含英文双引号（\"）",
                                L"提示", MB_OK | MB_ICONWARNING);
                    return TRUE;
                }
                wcscpy_s(g_intLinkTarget, _countof(g_intLinkTarget), s);
                g_intLinkConfirmed = TRUE;
                DestroyWindow(hwnd);
                return TRUE;
            }
            if (LOWORD(wParam) == IDCANCEL) {
                g_intLinkTarget[0] = 0;
                g_intLinkConfirmed = FALSE;
                DestroyWindow(hwnd);
                return TRUE;
            }
            break;
        }
        case WM_CLOSE:
            g_intLinkTarget[0] = 0;
            g_intLinkConfirmed = FALSE;
            DestroyWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// 弹出标题输入对话框（模态），返回 TRUE 且 g_intLinkTarget 为用户输入
static BOOL PromptIntLinkTarget(HWND hwndParent) {
    static BOOL registered = FALSE;
    if (!registered) {
        WNDCLASSEXW wc = {0};
        wc.cbSize = sizeof(WNDCLASSEXW);
        wc.lpfnWndProc = IntLinkPromptProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.lpszClassName = L"IntLinkPromptDlg";
        if (!RegisterClassExW(&wc)) return FALSE;
        registered = TRUE;
    }

    g_intLinkTarget[0] = 0;
    g_intLinkConfirmed = FALSE;

    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int dw = DPIS(330), dh = DPIS(140);
    HWND hDlg = CreateWindowExW(WS_EX_TOPMOST, L"IntLinkPromptDlg",
                                L"建立内部链接",
                                WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                (sw - dw) / 2, (sh - dh) / 2, dw, dh,
                                hwndParent, NULL, GetModuleHandleW(NULL), NULL);
    if (!hDlg) return FALSE;

    EnableWindow(hwndParent, FALSE);
    MSG msg = {0};
    int getMessageResult;
    while ((getMessageResult = GetMessageW(&msg, NULL, 0, 0)) > 0) {
        if (!IsWindow(hDlg)) break;
        if (!IsDialogMessageW(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!IsWindow(hDlg)) break;
    }
    if (getMessageResult <= 0) {
        if (getMessageResult == 0) {
            PostQuitMessage((int)msg.wParam);
        }
        if (IsWindow(hDlg)) {
            DestroyWindow(hDlg);
        }
        EnableWindow(hwndParent, TRUE);
        if (getMessageResult == -1) {
            MessageBoxW(hwndParent, L"内部链接对话框消息循环发生错误。",
                        L"错误", MB_ICONERROR);
        }
        return FALSE;
    }
    EnableWindow(hwndParent, TRUE);
    SetForegroundWindow(hwndParent);
    return g_intLinkConfirmed;
}

// 右键「建立内部链接」入口：选区文字 → 输入标题 → 替换为 HYPERLINK 域
static void CreateInternalLinkFromSelection(HWND hwnd) {
    if (GetWindowLongW(g_hEdit, GWL_STYLE) & ES_READONLY) {
        UpdateStatusBar(L"当前笔记为只读模式，无法建立链接");
        return;
    }

    CHARRANGE cr = {0, 0};
    SendMessageW(g_hEdit, EM_EXGETSEL, 0, (LPARAM)&cr);
    if (cr.cpMax - cr.cpMin <= 0) {
        MessageBoxW(hwnd, L"请先选中要作为链接显示的文字。", L"提示", MB_OK | MB_ICONINFORMATION);
        return;
    }

    if (!PromptIntLinkTarget(hwnd)) return;

    char *titleUtf8 = WideToUTF8(g_intLinkTarget);
    if (titleUtf8) {
        sqlite3_stmt *stmt = NULL;
        if (sqlite3_prepare_v2(g_db, "SELECT COUNT(*) FROM notes WHERE title = ?;",
                               -1, &stmt, NULL) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, titleUtf8, -1, SQLITE_TRANSIENT);
            int found = (sqlite3_step(stmt) == SQLITE_ROW &&
                         sqlite3_column_int(stmt, 0) > 0);
            sqlite3_finalize(stmt);
            if (!found) {
                WCHAR msg[512];
                swprintf_s(msg, _countof(msg),
                    L"当前数据库中未找到标题为「%s」的笔记。\n仍要建立此链接吗？",
                    g_intLinkTarget);
                if (MessageBoxW(hwnd, msg, L"提示", MB_YESNO | MB_ICONQUESTION) != IDYES) {
                    free(titleUtf8);
                    return;
                }
            }
        }
        free(titleUtf8);
    }

    char *rtf = NULL;
    if (!BuildIntLinkRtf(g_hEdit, g_intLinkTarget, &rtf)) {
        UpdateStatusBar(L"建立链接失败");
        return;
    }

    // 选区已被 BuildIntLinkRtf 恢复，直接以 RTF 片段替换
    SendMessageW(g_hEdit, EM_HIDESELECTION, FALSE, 0);
    RtfInBuffer in = {0};
    in.data = rtf;
    in.len = strlen(rtf);
    in.pos = 0;
    EDITSTREAM es = {0};
    es.dwCookie = (DWORD_PTR)&in;
    es.pfnCallback = EditStreamInCallback;
    SendMessageW(g_hEdit, EM_STREAMIN, SF_RTF | SFF_SELECTION, (LPARAM)&es);
    free(rtf);

    if (es.dwError != 0) {
        /* 流输入失败时选区可能已被部分替换/清空，不能再宣称成功并置脏 */
        UpdateStatusBar(L"建立链接失败：无法写入编辑区");
        return;
    }

    MarkCurrentNoteDirty();
    UpdateStatusBar(L"已建立内部链接");
}

/* 把一条附件链接行追加到 RTF 文档缓冲（独立于所有已有链接格式）：
       » 文件名
   其中 "» " 为普通文本，显示文本是**纯文件名**（蓝色下划线），
   域指令是 HYPERLINK "snowlite://file/<相对路径>"（可含一层子目录）。
   显示文本永远不含分隔符 —— 用户改显示名只改文件名那一段，
   目录由域指令携带，这样既保住"显示名即文件名"，又不给显示名留出路径逃逸口。
   点击走 EN_LINK → OpenInternalLinkFromEnlink 分流 → 安全打开。 */
static BOOL AppendAttachmentLinkRtf(char **buf, size_t *cap, size_t *len,
                                    const WCHAR *relPath,
                                    const WCHAR *displayName) {
    if (!buf || !cap || !len || !relPath || !*relPath ||
        !displayName || !*displayName) return FALSE;

    size_t nameLen = wcslen(relPath) + wcslen(displayName);
    size_t need = *len + nameLen * 24 + 1024;
    if (need > *cap) {
        size_t newCap = *cap ? *cap : 8192;
        while (newCap < need) newCap *= 2;
        char *nb = (char*)realloc(*buf, newCap);
        if (!nb) return FALSE;
        *buf = nb;
        *cap = newCap;
        /* realloc 不清零：首次分配时必须显式建立合法空串，
           否则后续追加会读到未初始化内容。 */
        if (*len == 0) (*buf)[0] = 0;
    }

    size_t w = *len;
    BOOL ok = TRUE;
    if (w == 0) {
        CHARFORMAT2W cf;
        ZeroMemory(&cf, sizeof(cf));
        cf.cbSize = sizeof(cf);
        SendMessageW(g_hEdit, EM_GETCHARFORMAT, SCF_DEFAULT, (LPARAM)&cf);

        ok = ok && AppendRtfLit(*buf, *cap, &w,
            "{\\rtf1\\ansi\\uc1{\\fonttbl{\\f0");
        if (cf.bCharSet) {
            char esc[32];
            sprintf_s(esc, _countof(esc), "\\fcharset%d", cf.bCharSet);
            ok = ok && AppendRtfLit(*buf, *cap, &w, esc);
        }
        ok = ok && AppendRtfLit(*buf, *cap, &w, " ");
        ok = ok && AppendEscapedRtfW(*buf, *cap, &w,
            cf.szFaceName[0] ? cf.szFaceName : L"Microsoft YaHei");
        ok = ok && AppendRtfLit(*buf, *cap, &w, ";}}{\\colortbl;\\red0\\green0\\blue100;}");
    }

    /* 4 空格缩进 + "» "(U+00BB) + 蓝色下划线附件链接域。
       缩进空格必须写成 "\ "（转义空格）：每条都以 \par 结尾，下一条开头的
       第一个裸空格会被 RTF 当作控制字分隔符吞掉 —— 结果只有第一条是 4 空格、
       其余都是 3 空格，看起来就是"第一条多缩进一格"。 */
    ok = ok && AppendRtfLit(*buf, *cap, &w,
        "\\ \\ \\ \\ \\u187? {\\field{\\*\\fldinst{ HYPERLINK \"snowlite://file/");
    ok = ok && AppendEscapedRtfW(*buf, *cap, &w, relPath);
    ok = ok && AppendRtfLit(*buf, *cap, &w, "\"}}{\\fldrslt{\\cf1\\ul ");
    ok = ok && AppendEscapedRtfW(*buf, *cap, &w, displayName);
    ok = ok && AppendRtfLit(*buf, *cap, &w, "}}}\\par");
    if (!ok) return FALSE;   /* 缓冲不足整体放弃，不写入半截域 */
    *len = w;
    return TRUE;
}

/* 插入点若落在"行首空白之后"，回退到该行行首。
   附件链接每条都以 "\par" 收尾、自成一个段落：后续条目从行首开始排，
   而第一条是直接接在光标后面的 —— 光标前若已有缩进空格（用户敲的、
   或拖入释放点落在缩进之后），第一条就会比其余条目多缩进一截。 */
static int SnapInsertPosToLineStart(HWND hEdit, int pos, int *lineStartOut) {
    int line, lineStart;
    WCHAR buf[256];
    TEXTRANGEW tr;

    if (lineStartOut) *lineStartOut = -1;
    if (!hEdit || pos <= 0) return pos;

    line = (int)SendMessageW(hEdit, EM_EXLINEFROMCHAR, 0, (LPARAM)pos);
    if (line < 0) return pos;
    lineStart = (int)SendMessageW(hEdit, EM_LINEINDEX, (WPARAM)line, 0);
    if (lineStart < 0 || lineStart >= pos) return pos;
    /* 注意：只有确认这一段全是空白之后才把行首告诉调用方。
       提前赋值会让调用方把正文当成"缩进空白"一起替换掉（实测踩过这个坑）。 */

    /* 中间内容比缓冲还长，说明前面不是一小段空白，不必处理 */
    if (pos - lineStart > (int)_countof(buf) - 1) return pos;

    tr.chrg.cpMin = lineStart;
    tr.chrg.cpMax = pos;
    tr.lpstrText = buf;
    buf[0] = 0;
    if (SendMessageW(hEdit, EM_GETTEXTRANGE, 0, (LPARAM)&tr) <= 0) return pos;

    for (const WCHAR *p = buf; *p; p++) {
        /* 含全角空格：中文用户常用它做缩进 */
        if (*p != L' ' && *p != L'\t' && *p != L'\u3000') return pos;
    }
    if (lineStartOut) *lineStartOut = lineStart;
    return lineStart;
}

static BOOL OpenAttachmentByName(const WCHAR *name, BOOL allowUrl);
static BOOL OpenAttachmentWithFallback(const WCHAR *displayName,
                                       const WCHAR *fieldRelPath,
                                       BOOL allowUrl);
static BOOL ExtractRealTextLineAtClick(HWND hEdit, int clickPos, WCHAR *lineOut, int lineOutCch);
static BOOL ExtractRealTextLineAtClickEx(HWND hEdit, int clickPos, WCHAR *lineOut,
                                         int lineOutCch, int *lineStartOut);
static BOOL ExtractAttachmentNamesInLine(const WCHAR *rawLine, int cpInLine,
                                         WCHAR *fieldName, size_t fieldCch,
                                         WCHAR *displayName, size_t displayCch);
static BOOL IsValidFileName(const WCHAR *fileName);
static BOOL IsValidAttachmentSegment(const WCHAR *seg, size_t len, BOOL isDir);
static BOOL IsValidAttachmentSubDir(const WCHAR *dir);
static BOOL IsValidAttachmentRelPath(const WCHAR *rel);
static const WCHAR *AttachmentRelFileName(const WCHAR *rel);
static int BuildAttachmentCandidates(const WCHAR *displayName,
                                     const WCHAR *fieldRelPath,
                                     WCHAR cand[ATTACH_CAND_MAX][ATTACH_REL_MAX_CCH],
                                     int maxCount);

/* 取附件链接的显示名与域指令名（两者都可能与 files 里的实际文件对不上，
   因此打开时按"显示名优先、域指令名回退"两条路都试）。
   域驱动解析，不依赖 "»" 后的空格 —— Win7 RichEdit 4.1 文本流形态与
   Win10 msftedit 不同（\u187? 回退符 / fldinst 前导空格差异），按前缀
   匹配会整体失败。 */
static BOOL ResolveAttachmentNames(HWND hEdit, int cpNear,
                                   const WCHAR *fieldNameHint,
                                   WCHAR *displayOut, size_t displayCch,
                                   WCHAR *fieldOut, size_t fieldCch) {
    WCHAR line[2048];
    int lineStart = -1;

    if (displayOut && displayCch) displayOut[0] = 0;
    if (fieldOut && fieldCch) fieldOut[0] = 0;

    if (hEdit && ExtractRealTextLineAtClickEx(hEdit, cpNear, line, _countof(line),
                                              &lineStart)) {
        int cpInLine = (lineStart >= 0) ? (cpNear - lineStart) : -1;
        WCHAR f[MAX_PATH * 2], d[MAX_PATH * 2];
        if (ExtractAttachmentNamesInLine(line, cpInLine, f, _countof(f),
                                         d, _countof(d))) {
            if (displayOut && displayCch && d[0] && IsValidFileName(d)) {
                wcscpy_s(displayOut, displayCch, d);
            }
            if (fieldOut && fieldCch && f[0] && IsValidAttachmentRelPath(f)) {
                wcscpy_s(fieldOut, fieldCch, f);
            }
        }
    }

    /* 域指令名兜底：EN_LINK 范围里读到的名字 */
    if (fieldOut && fieldCch && fieldOut[0] == 0 &&
        fieldNameHint && *fieldNameHint && IsValidAttachmentRelPath(fieldNameHint)) {
        wcscpy_s(fieldOut, fieldCch, fieldNameHint);
    }

    return (displayOut && displayOut[0]) || (fieldOut && fieldOut[0]);
}

// EN_LINK 点击处理：解析域指令中的 snowlite://标题 并打开目标笔记，
// 或 snowlite://file/文件名 打开本地附件。
// msftedit（RICHEDIT50W）：EN_LINK 的 chrg 即域指令中的 URL 文本范围，
// 直接读取该范围即可取得 snowlite://标题 或 snowlite://file/文件名；
// RichEdit20W 回退：chrg 为链接显示文字范围，需向前扫描紧邻的域指令。

static BOOL OpenInternalLinkFromEnlink(ENLINK *el) {
    WCHAR title[256] = L"";

    int len = el->chrg.cpMax - el->chrg.cpMin;
    if (len > 0 && len < 255) {
        WCHAR *range = (WCHAR*)calloc((size_t)len + 1, sizeof(WCHAR));
        if (range) {
            TEXTRANGEW tr;
            tr.chrg = el->chrg;
            tr.lpstrText = range;
            int n = (int)SendMessageW(g_hEdit, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
            range[(n >= 0 && n <= len) ? n : 0] = 0;
            WCHAR *scheme = wcsstr(range, L"snowlite://");
            if (scheme) {
                wcsncpy_s(title, _countof(title), scheme + INTLINK_SCHEME_LEN, _TRUNCATE);
                size_t tlen = wcslen(title);
                if (tlen > 0 && title[tlen - 1] == L'"') title[tlen - 1] = 0;
            }
            free(range);
        }
    }

    if (title[0] == 0 && el->chrg.cpMin > 0) {
        int back = el->chrg.cpMin < 1024 ? el->chrg.cpMin : 1024;
        WCHAR *before = (WCHAR*)calloc((size_t)back + 1, sizeof(WCHAR));
        if (before) {
            TEXTRANGEW tr;
            tr.chrg.cpMin = el->chrg.cpMin - back;
            tr.chrg.cpMax = el->chrg.cpMin;
            tr.lpstrText = before;
            int n = (int)SendMessageW(g_hEdit, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
            before[(n >= 0 && n <= back) ? n : 0] = 0;
            WCHAR *scheme = NULL;
            for (WCHAR *p = before; (p = wcsstr(p, L"snowlite://")) != NULL; p++) {
                scheme = p;  // 取最近一次出现（即紧邻本链接的域指令）
            }
            if (scheme) {
                wcsncpy_s(title, _countof(title), scheme + INTLINK_SCHEME_LEN, _TRUNCATE);
                size_t tlen = wcslen(title);
                if (tlen > 0 && title[tlen - 1] == L'"') title[tlen - 1] = 0;
            }
            free(before);
        }
    }

    WCHAR *s = title;
    while (*s == L' ' || *s == L'\t') s++;
    size_t slen = wcslen(s);
    while (slen > 0 && (s[slen-1] == L' ' || s[slen-1] == L'\t')) s[--slen] = 0;
    if (slen == 0) return FALSE;

    /* 本地附件链接域：snowlite://file/文件名（此处 s 已剥掉 snowlite://），
       复用附件安全校验打开，不走笔记标题查库。
       文件名以链接的**显示文本**为准：用户手工把显示名改成 files 里实际存在的
       文件名后，域指令里仍是旧名，按域指令打开会误报"文件不存在"。 */
    if (_wcsnicmp(s, FILELINK_SUBPREFIX, FILELINK_SUBPREFIX_LEN) == 0) {
        WCHAR display[MAX_PATH * 2], field[MAX_PATH * 2];
        if (!ResolveAttachmentNames(g_hEdit, el->chrg.cpMin,
                                    s + FILELINK_SUBPREFIX_LEN,
                                    display, _countof(display),
                                    field, _countof(field))) {
            return FALSE;
        }
        /* 显示名优先，域指令名回退：两者任一在 files 里存在即可打开 */
        return OpenAttachmentWithFallback(
            display[0] ? display : field,
            field[0] ? field : NULL, FALSE);
    }

    char *titleUtf8 = WideToUTF8(s);
    if (!titleUtf8) return FALSE;

    int noteId = -1;
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(g_db,
            "SELECT id FROM notes WHERE title = ? ORDER BY id LIMIT 1;",
            -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, titleUtf8, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW) noteId = sqlite3_column_int(stmt, 0);
        sqlite3_finalize(stmt);
    }
    free(titleUtf8);

    if (noteId == -1) {
        WCHAR msg[512];
        swprintf_s(msg, _countof(msg), L"未找到链接目标笔记：「%s」\n（可能已被改名或删除）", s);
        MessageBoxW(g_hMainWnd, msg, L"内部链接", MB_ICONWARNING);
        return TRUE;
    }

    // 不在 EN_LINK 通知回调内直接重载编辑器（避免控件重入），改为投递消息延迟导航
    wcscpy_s(g_intLinkOpenTitle, _countof(g_intLinkOpenTitle), s);
    PostMessageW(g_hMainWnd, WM_OPEN_INTLINK, (WPARAM)noteId, (LPARAM)g_dbGeneration);
    return TRUE;
}

typedef struct {
    WCHAR dbPath[MAX_PATH * 2];
    LONG generation;     /* 创建时的回填代际：切库/退出后与当前代际不符即自停 */
    HANDLE hStopEvent;   /* 线程自持的事件副本。主线程关闭自己那份句柄不影响本线程，
                            彻底消除"对已关闭句柄等待 → WAIT_FAILED 被当成未停止、
                            线程反而继续写旧库"的窗口。线程退出时自行关闭。 */
} BackfillArg;

static BOOL IsBackfillStopRequested(void) {
    /* 没有活动的停止事件（启动初期、或事件已关闭）时不存在需要中止的
       回填线程或流输入，必须先返回 FALSE：否则首次切库/初始化递增代际后、
       BackfillPlainTextIndex 尚未建事件之前，代际不等会误中止 EM_STREAMIN，
       导致所有笔记按 RTF 源码纯文本显示。 */
    if (!g_hBackfillStopEvent) return FALSE;
    /* 代际不匹配说明所属库已切换/程序正在退出，旧线程立即自行终止，
       不再访问可能被关闭的旧停止事件句柄。 */
    if (g_backfillEventGeneration != g_backfillGeneration) return TRUE;
    return WaitForSingleObject(g_hBackfillStopEvent, 0) == WAIT_OBJECT_0;
}

/* 回填线程专用：必须带自己的代际快照与自己的事件句柄副本。
   切库/退出把主线程那份事件关闭后（尤其等待超时场景），旧线程若仍按"无事件即继续"
   跑下去，会继续写已经切换掉的库；更隐蔽的是对已关闭句柄 WaitForSingleObject 会返回
   WAIT_FAILED，被 `== WAIT_OBJECT_0` 判成"未停止"而继续跑。句柄副本由线程独占持有，
   主线程怎么关都影响不到它。 */
static BOOL IsBackfillStopRequestedFor(LONG myGeneration, HANDLE hStopEvent) {
    if (g_backfillEventGeneration != g_backfillGeneration) return TRUE;
    if (myGeneration != g_backfillGeneration) return TRUE;
    if (!hStopEvent) return TRUE;   /* 没拿到事件副本：立即停止 */
    return WaitForSingleObject(hStopEvent, 0) == WAIT_OBJECT_0;
}

static DWORD WINAPI BackfillThreadProc(LPVOID param) {
    BackfillArg *arg = (BackfillArg*)param;
    if (!arg) return 1;

    WCHAR dbPath[MAX_PATH * 2];
    wcscpy_s(dbPath, _countof(dbPath), arg->dbPath);
    const LONG myGeneration = arg->generation;
    HANDLE hStopEvent = arg->hStopEvent;
    free(arg);

    if (IsBackfillStopRequestedFor(myGeneration, hStopEvent)) {
        if (hStopEvent) CloseHandle(hStopEvent);
        return 0;
    }

    HRESULT hrCom = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    BOOL comInitialized = SUCCEEDED(hrCom);

    sqlite3 *db = NULL;
    if (sqlite3_open16(dbPath, &db) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        if (comInitialized) CoUninitialize();
        if (hStopEvent) CloseHandle(hStopEvent);
        return 1;
    }
    sqlite3_busy_timeout(db, 10000);

    /* 先只读收集待回填 id，再分批更新：
       不在同一连接上边扫描 notes 边 UPDATE 同一张表，也不跨 COMMIT 边界
       继续 step 活跃 SELECT 游标（SQLite 对这两种用法均属未定义行为）。 */
    int *ids = NULL;
    size_t idCount = 0, idCap = 0;
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db,
            "SELECT id FROM notes WHERE plain_text IS NULL AND encrypted = 0;",
            -1, &stmt, NULL) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            if (IsBackfillStopRequestedFor(myGeneration, hStopEvent)) break;
            if (idCount >= idCap) {
                size_t newCap = idCap ? idCap * 2 : 128;
                if (newCap < idCap || newCap > SIZE_MAX / sizeof(int)) break;
                int *newIds = (int*)realloc(ids, newCap * sizeof(int));
                if (!newIds) break;
                ids = newIds;
                idCap = newCap;
            }
            ids[idCount++] = sqlite3_column_int(stmt, 0);
        }
        sqlite3_finalize(stmt);
        stmt = NULL;
    }

    const int BATCH_SIZE = 50;
    for (size_t start = 0; start < idCount &&
         !IsBackfillStopRequestedFor(myGeneration, hStopEvent); ) {
        size_t end = start + (size_t)BATCH_SIZE;
        if (end > idCount) end = idCount;

        if (sqlite3_exec(db, "BEGIN IMMEDIATE TRANSACTION;", NULL, NULL, NULL) != SQLITE_OK) {
            break;
        }

        BOOL batchOk = TRUE;
        for (size_t i = start; i < end; i++) {
            if (IsBackfillStopRequestedFor(myGeneration, hStopEvent)) { batchOk = FALSE; break; }

            int id = ids[i];
            char *contentCopy = NULL;
            sqlite3_stmt *one = NULL;
            if (sqlite3_prepare_v2(db, "SELECT content FROM notes WHERE id = ?;",
                                   -1, &one, NULL) == SQLITE_OK) {
                sqlite3_bind_int(one, 1, id);
                if (sqlite3_step(one) == SQLITE_ROW) {
                    const char *c = (const char*)sqlite3_column_text(one, 0);
                    contentCopy = c ? _strdup(c) : NULL;
                }
                sqlite3_finalize(one);
            }

            char *plain = RtfToPlainTextUTF8(contentCopy ? contentCopy : "");
            free(contentCopy);
            BOOL rowOk = TRUE;
            sqlite3_stmt *upd = NULL;
            if (plain && sqlite3_prepare_v2(db, "UPDATE notes SET plain_text = ? WHERE id = ?;",
                                            -1, &upd, NULL) == SQLITE_OK) {
                sqlite3_bind_text(upd, 1, plain, -1, SQLITE_TRANSIENT);
                sqlite3_bind_int(upd, 2, id);
                int stepRc = sqlite3_step(upd);
                if (stepRc != SQLITE_DONE && stepRc != SQLITE_ROW) {
                    rowOk = FALSE;
                }
                sqlite3_finalize(upd);
            }
            free(plain);
            if (!rowOk) { batchOk = FALSE; break; }
        }

        if (!batchOk ||
            sqlite3_exec(db, "COMMIT;", NULL, NULL, NULL) != SQLITE_OK) {
            sqlite3_exec(db, "ROLLBACK;", NULL, NULL, NULL);
            break;
        }
        start = end;
    }
    free(ids);
    sqlite3_close(db);
    if (comInitialized) CoUninitialize();
    if (hStopEvent) CloseHandle(hStopEvent);
    return 0;
}

static BOOL ReapBackfillThreads(BOOL waitAll) {
    size_t writeIndex = 0;
    BOOL allStopped = TRUE;
    ULONGLONG deadline = waitAll
        ? GetTickCount64() + BACKFILL_SHUTDOWN_WAIT_MS
        : 0;

    for (size_t i = 0; i < g_backfillThreadCount; i++) {
        HANDLE hThread = g_hBackfillThreads[i];
        DWORD waitMs = 0;
        if (waitAll) {
            ULONGLONG now = GetTickCount64();
            waitMs = now < deadline ? (DWORD)(deadline - now) : 0;
        }

        DWORD waitResult = WaitForSingleObject(hThread, waitMs);
        if (waitResult == WAIT_OBJECT_0) {
            CloseHandle(hThread);
        } else if (waitAll || waitResult == WAIT_FAILED) {
            allStopped = FALSE;
            CloseHandle(hThread);
        } else {
            allStopped = FALSE;
            g_hBackfillThreads[writeIndex++] = hThread;
        }
    }
    g_backfillThreadCount = writeIndex;

    if (waitAll) {
        free(g_hBackfillThreads);
        g_hBackfillThreads = NULL;
        g_backfillThreadCapacity = 0;
    }
    return allStopped;
}

static BOOL EnsureBackfillThreadCapacity(void) {
    if (g_backfillThreadCount < g_backfillThreadCapacity) return TRUE;

    size_t newCapacity = g_backfillThreadCapacity ? g_backfillThreadCapacity * 2 : 4;
    HANDLE *newThreads = (HANDLE*)realloc(
        g_hBackfillThreads, newCapacity * sizeof(HANDLE));
    if (!newThreads) return FALSE;

    g_hBackfillThreads = newThreads;
    g_backfillThreadCapacity = newCapacity;
    return TRUE;
}

void BackfillPlainTextIndex(sqlite3 *db) {
    if (!db) return;

    ReapBackfillThreads(FALSE);

    if (g_backfillThreadCount > 0) return;

    sqlite3_stmt *checkStmt = NULL;
    BOOL needProcess = FALSE;
    if (sqlite3_prepare_v2(db,
            "SELECT 1 FROM notes WHERE plain_text IS NULL AND encrypted = 0 LIMIT 1;",
            -1, &checkStmt, NULL) == SQLITE_OK) {
        needProcess = (sqlite3_step(checkStmt) == SQLITE_ROW);
        sqlite3_finalize(checkStmt);
    }
    if (!needProcess) return;

    if (!g_hBackfillStopEvent) {
        g_hBackfillStopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
        if (!g_hBackfillStopEvent) return;
        g_backfillEventGeneration = g_backfillGeneration;
    }
    if (!EnsureBackfillThreadCapacity()) return;

    BackfillArg *arg = (BackfillArg*)calloc(1, sizeof(BackfillArg));
    if (!arg) return;
    wcscpy_s(arg->dbPath, _countof(arg->dbPath), g_currentDbPath);
    /* ⚠ 必须显式写入代际：漏写会让线程读到未初始化堆值，第一行比较就不等，
       回填线程一启动就退出 —— 整个 plain_text 回填链路（含老库正文搜索、
       空笔记清理判据）静默失效。calloc 只是兜底，不能替代这一行。 */
    arg->generation = g_backfillGeneration;
    /* 事件句柄副本交给线程独占：主线程关闭自己那份时线程手里的仍然有效 */
    if (!DuplicateHandle(GetCurrentProcess(), g_hBackfillStopEvent,
                         GetCurrentProcess(), &arg->hStopEvent,
                         0, FALSE, DUPLICATE_SAME_ACCESS)) {
        free(arg);
        return;
    }

    HANDLE hThread = CreateThread(NULL, 0, BackfillThreadProc, arg, 0, NULL);
    if (hThread) {
        g_hBackfillThreads[g_backfillThreadCount++] = hThread;
    } else {
        CloseHandle(arg->hStopEvent);
        free(arg);
    }
}

BOOL RtfContainsOversizedImage(const char *rtf, size_t limitBytes, size_t *foundBytes) {
    const char *p;
    size_t maxBytes = 0;

    if (foundBytes) *foundBytes = 0;
    if (!rtf) return FALSE;

    p = rtf;
    while (*p) {
        /* 跳过 RTF 转义序列 \\, \{, \}，避免字面文本被误判为图片控制字 */
        if (*p == '\\' && (p[1] == '\\' || p[1] == '{' || p[1] == '}')) {
            p += 2;
            continue;
        }
        if (strncmp(p, "\\pict", 5) == 0) {
            if (RtfImagePayloadExceedsLimit(p, "\\pict", limitBytes, &maxBytes)) {
                if (foundBytes) *foundBytes = maxBytes;
                return TRUE;
            }
            p += 5;
            continue;
        }

        if (strncmp(p, "\\objdata", 8) == 0) {
            if (RtfImagePayloadExceedsLimit(p, "\\objdata", limitBytes, &maxBytes)) {
                if (foundBytes) *foundBytes = maxBytes;
                return TRUE;
            }
            p += 8;
            continue;
        }

        p++;
    }

    if (foundBytes) *foundBytes = maxBytes;
    return FALSE;
}

BOOL ClipboardHasOversizedImage(HWND hwnd, DWORD *sizeOut) {
    BOOL oversized = FALSE;
    DWORD size = 0;
    UINT fmtPng = RegisterClipboardFormatW(L"PNG");
    UINT fmtRtf = RegisterClipboardFormatW(L"Rich Text Format");

    if (sizeOut) *sizeOut = 0;
    if (!OpenClipboard(hwnd)) return FALSE;

    if (IsClipboardFormatAvailable(CF_DIB)) {
        HGLOBAL hData = (HGLOBAL)GetClipboardData(CF_DIB);
        if (hData) {
            SIZE_T dataSize = GlobalSize(hData);
            if (dataSize >= sizeof(BITMAPINFOHEADER)) {
                BITMAPINFOHEADER *pBMI = (BITMAPINFOHEADER*)GlobalLock(hData);
                if (pBMI) {
                    size = EstimateDibImageBytes(pBMI->biWidth, pBMI->biHeight,
                                                 pBMI->biBitCount, pBMI->biSizeImage);
                    GlobalUnlock(hData);
                    if (size > MAX_PASTE_IMAGE_BYTES) {
                        oversized = TRUE;
                        goto cleanup;
                    }
                }
            }
        }
    }

#ifdef CF_DIBV5
    if (!oversized && IsClipboardFormatAvailable(CF_DIBV5)) {
        HGLOBAL hData = (HGLOBAL)GetClipboardData(CF_DIBV5);
        if (hData) {
            SIZE_T dataSize = GlobalSize(hData);
            if (dataSize >= sizeof(BITMAPV5HEADER)) {
                BITMAPV5HEADER *pBMI = (BITMAPV5HEADER*)GlobalLock(hData);
                if (pBMI) {
                    size = EstimateDibImageBytes(pBMI->bV5Width, pBMI->bV5Height,
                                                 pBMI->bV5BitCount, pBMI->bV5SizeImage);
                    GlobalUnlock(hData);
                    if (size > MAX_PASTE_IMAGE_BYTES) {
                        oversized = TRUE;
                        goto cleanup;
                    }
                }
            }
        }
    }
#endif

    if (!oversized && fmtPng && IsClipboardFormatAvailable(fmtPng)) {
        HGLOBAL hData = (HGLOBAL)GetClipboardData(fmtPng);
        if (hData) {
            size = (DWORD)GlobalSize(hData);
            if (size > MAX_PASTE_IMAGE_BYTES) {
                oversized = TRUE;
                goto cleanup;
            }
        }
    }

    if (!oversized && IsClipboardFormatAvailable(CF_BITMAP)) {
        HBITMAP hbmp = (HBITMAP)GetClipboardData(CF_BITMAP);
        if (hbmp) {
            BITMAP bm;
            if (GetObject(hbmp, sizeof(bm), &bm) == sizeof(bm)) {
                int bpp = bm.bmBitsPixel ? bm.bmBitsPixel : 32;
                ULONGLONG rawSize = ((ULONGLONG)bm.bmWidth * (ULONGLONG)bm.bmHeight * (ULONGLONG)bpp + 7) / 8;
                size = (rawSize > 0xFFFFFFFFULL) ? 0xFFFFFFFFUL : (DWORD)rawSize;
                if (size > MAX_PASTE_IMAGE_BYTES) {
                    oversized = TRUE;
                    goto cleanup;
                }
            }
        }
    }

    if (!oversized && IsClipboardFormatAvailable(CF_ENHMETAFILE)) {
        HENHMETAFILE hemf = (HENHMETAFILE)GetClipboardData(CF_ENHMETAFILE);
        if (hemf) {
            size = GetEnhMetaFileBits(hemf, 0, NULL);
            if (size > MAX_PASTE_IMAGE_BYTES) {
                oversized = TRUE;
                goto cleanup;
            }
        }
    }

    if (!oversized && fmtRtf && IsClipboardFormatAvailable(fmtRtf)) {
        HGLOBAL hData = (HGLOBAL)GetClipboardData(fmtRtf);
        if (hData) {
            SIZE_T globalSize = GlobalSize(hData);
            char *data = (char*)GlobalLock(hData);
            if (data) {
                if (BufferContainsA(data, globalSize, "\\pict") ||
                    BufferContainsA(data, globalSize, "\\objdata")) {
                    char *rtfCopy = (char*)malloc(globalSize + 1);
                    size_t foundSize = 0;
                    if (rtfCopy) {
                        memcpy(rtfCopy, data, globalSize);
                        rtfCopy[globalSize] = 0;
                        if (RtfContainsOversizedImage(rtfCopy, MAX_PASTE_IMAGE_BYTES, &foundSize)) {
                            size = (DWORD)foundSize;
                            oversized = TRUE;
                        }
                        free(rtfCopy);
                    }
                }
                GlobalUnlock(hData);
                if (oversized) goto cleanup;
            }
        }
    }

cleanup:
    if (oversized && sizeOut) *sizeOut = size;
    CloseClipboard();
    return oversized;
}
// ==================== 虚拟 ListView 包装函数 ====================
static int List_GetCount(void) { return g_noteItemCount; }
static int List_GetItemId(int index) {
    if (index < 0 || index >= g_noteItemCount) return -1;
    return g_noteItems[index].id;
}
/* 列表支持多选（Shift 连续 / Ctrl 点选），因此"当前项"以焦点项为准：
   焦点项被选中时返回它，否则退回第一个选中项；单选场景下两者一致，行为不变。 */
static int List_GetSelectedIndex(void) {
    int focused = ListView_GetNextItem(g_hList, -1, LVNI_FOCUSED);
    if (focused >= 0 &&
        (ListView_GetItemState(g_hList, focused, LVIS_SELECTED) & LVIS_SELECTED)) {
        return focused;
    }
    return ListView_GetNextItem(g_hList, -1, LVNI_SELECTED);
}
/* 只选中指定项（先清掉其它选中项）。所有程序化"跳到某条笔记"的调用都走这里，
   多选开启后必须显式清场，否则旧的多选会残留。 */
static void List_SetSelected(int index) {
    g_suppressListNotify = TRUE;
    ListView_SetItemState(g_hList, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    if (index >= 0) {
        ListView_SetItemState(g_hList, index, LVIS_SELECTED | LVIS_FOCUSED,
                              LVIS_SELECTED | LVIS_FOCUSED);
    }
    g_suppressListNotify = FALSE;
}
static void List_ClearSelection(void) {
    g_suppressListNotify = TRUE;
    ListView_SetItemState(g_hList, -1, 0, LVIS_SELECTED);
    g_suppressListNotify = FALSE;
}
/* 收集当前所有选中项的笔记 id，返回条数（最多 maxCount）。 */
static int List_GetSelectedIds(int *ids, int maxCount) {
    int count = 0;
    if (!ids || maxCount <= 0 || !g_hList) return 0;
    int idx = -1;
    while ((idx = ListView_GetNextItem(g_hList, idx, LVNI_SELECTED)) >= 0) {
        int noteId = List_GetItemId(idx);
        if (noteId <= 0) continue;
        ids[count++] = noteId;
        if (count >= maxCount) break;
    }
    return count;
}
/* 选中项的真实条数（不受数组容量限制），用于在超出处理上限时如实告知用户。 */
static int List_GetSelectedCount(void) {
    int count = 0;
    if (!g_hList) return 0;
    int idx = -1;
    while ((idx = ListView_GetNextItem(g_hList, idx, LVNI_SELECTED)) >= 0) {
        if (List_GetItemId(idx) > 0) count++;
    }
    return count;
}
static int List_GetTopIndex(void) {
    return ListView_GetTopIndex(g_hList);
}
static void List_SetTopIndex(int index) {
    if (index < 0) index = 0;
    if (index >= g_noteItemCount) index = g_noteItemCount - 1;
    ListView_EnsureVisible(g_hList, index, FALSE);
}
static BOOL List_GetItemText(int index, WCHAR *buf) {
    if (index >= 0 && index < g_noteItemCount && buf) {
        wcsncpy(buf, g_noteItems[index].display, 511);
        buf[511] = 0;
        return TRUE;
    }
    if (buf) buf[0] = 0;
    return FALSE;
}
static int List_FindIndexById(int noteId) {
    for (int i = 0; i < g_noteItemCount; i++) {
        if (g_noteItems[i].id == noteId) return i;
    }
    return -1;
}
static void List_Clear(void) {
    g_noteItemCount = 0;
    if (g_hList) ListView_SetItemCountEx(g_hList, 0, 0);
}
static void EscapeFts5Query(const char *input, char *output, int outputSize) {
    int j = 0;
    if (outputSize < 3) { if (outputSize > 0) output[0] = 0; return; }
    output[j++] = '"';
    for (int i = 0; input[i] && j < outputSize - 3; i++) {
        if (input[i] == '"') { output[j++] = '"'; output[j++] = '"'; }
        else output[j++] = input[i];
    }
    output[j++] = '"';
    output[j] = 0;
}

// ==================== 公共函数：获取笔记显示文本 ====================
/* 用调用方已 prepare 好的语句取显示文本（不 finalize，调用方负责）。
   批量刷新成百上千条时复用同一条语句，避免每条都重新解析 SQL。 */
static BOOL GetNoteDisplayTextWithStmt(sqlite3_stmt *stmt, int noteId,
                                       WCHAR *display, int displaySize) {
    if (!stmt || !display || displaySize <= 1) return FALSE;

    sqlite3_reset(stmt);
    sqlite3_bind_int(stmt, 1, noteId);
    if (sqlite3_step(stmt) != SQLITE_ROW) return FALSE;

    const char *title = (const char*)sqlite3_column_text(stmt, 0);
    int marked = sqlite3_column_int(stmt, 1);
    int encrypted = sqlite3_column_int(stmt, 2);
    int readOnly = sqlite3_column_int(stmt, 3);

    WCHAR wtitle[256];
    if (!title || title[0] == '\0') {
        wcscpy(wtitle, L"(无标题)");
    } else {
        UTF8ToWide(title, wtitle, 256);
    }

    WCHAR prefix[16] = L"";
    if (readOnly) wcscat(prefix, L"·");
    if (encrypted) wcscat(prefix, L"!");
    if (marked) wcscat(prefix, L"*");

    if (prefix[0]) {
        _snwprintf_s(display, displaySize, _TRUNCATE, L"%s %s", prefix, wtitle);
    } else {
        wcsncpy(display, wtitle, displaySize - 1);
        display[displaySize - 1] = 0;
    }
    return TRUE;
}

BOOL GetNoteDisplayText(int noteId, WCHAR *display, int displaySize) {
    const char *sql = "SELECT title, marked, encrypted, read_only FROM notes WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    BOOL result = FALSE;

    if (sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return FALSE;
    }
    result = GetNoteDisplayTextWithStmt(stmt, noteId, display, displaySize);
    sqlite3_finalize(stmt);
    return result;
}

// ==================== 公共函数：更新列表中指定笔记的显示 ====================
/* 只刷新列表里该笔记的显示文本，不动选择状态。
   批量操作（多选只读等）后使用，避免把用户的多选清成单选。 */
static BOOL RefreshNoteDisplayInList(int noteId) {
    WCHAR display[512];
    if (!GetNoteDisplayText(noteId, display, 512)) {
        return FALSE;
    }
    int idx = List_FindIndexById(noteId);
    if (idx < 0) {
        return FALSE;
    }
    wcsncpy(g_noteItems[idx].display, display, 511);
    g_noteItems[idx].display[511] = 0;
    ListView_RedrawItems(g_hList, idx, idx);
    return TRUE;
}

BOOL UpdateNoteInList(int noteId) {
    if (!RefreshNoteDisplayInList(noteId)) {
        return FALSE;
    }
    int idx = List_FindIndexById(noteId);
    UpdateWindow(g_hList);
    List_SetSelected(idx);
    return TRUE;
}

void CenterWindow(HWND hwnd) {
    RECT rc;
    GetWindowRect(hwnd, &rc);
    int width = rc.right - rc.left;
    int height = rc.bottom - rc.top;
    
    HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {0};
    mi.cbSize = sizeof(mi);
    int x, y;
    
    if (GetMonitorInfo(hMon, &mi)) {
        int workWidth = mi.rcWork.right - mi.rcWork.left;
        int workHeight = mi.rcWork.bottom - mi.rcWork.top;
        x = mi.rcWork.left + (workWidth - width) / 2;
        y = mi.rcWork.top + (workHeight - height) / 2 - DPIS(20);
        if (x < mi.rcWork.left) x = mi.rcWork.left;
        if (y < mi.rcWork.top) y = mi.rcWork.top;
    } else {
        int screenWidth = GetSystemMetrics(SM_CXSCREEN);
        int screenHeight = GetSystemMetrics(SM_CYSCREEN);
        x = (screenWidth - width) / 2;
        y = (screenHeight - height) / 2 - DPIS(20);
        if (x < 0) x = 0;
        if (y < 0) y = 0;
    }
    
    SetWindowPos(hwnd, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

int g_noteTotalCount = 0;
BOOL g_noteTotalCountValid = FALSE;

void UpdateNoteTotalCountCache(void) {
    if (!g_db) {
        g_noteTotalCount = 0;
        g_noteTotalCountValid = TRUE;
        return;
    }
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(g_db, "SELECT COUNT(*) FROM notes", -1, &stmt, NULL) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            g_noteTotalCount = sqlite3_column_int(stmt, 0);
        }
        sqlite3_finalize(stmt);
    }
    g_noteTotalCountValid = TRUE;
}

/* 状态栏分区：右侧状态区按实际文本宽度靠右对齐，右端距窗口右缘留 DPIS(20)，
   避免贴边裁切，也避免像早期版本那样把文字整体推得太靠左。所有尺寸按 DPI 缩放。 */
static void GetStatusBarParts(int barWidth, int parts[3], int *rightPartWidth) {
    int leftPartWidth = DPIS(120);
    int rightPad = DPIS(20);        /* 右端留白：不贴边，也不大段空出 */
    int maxRightWidth = DPIS(300);  /* 右分区最大宽度，容纳常规提示 */
    int avail = barWidth - leftPartWidth - rightPad;
    if (avail < 0) avail = 0;
    if (maxRightWidth > avail) maxRightWidth = avail;
    parts[0] = leftPartWidth;
    parts[1] = barWidth - rightPad - maxRightWidth;
    if (parts[1] < parts[0]) parts[1] = parts[0];
    parts[2] = -1;
    if (rightPartWidth) *rightPartWidth = barWidth - parts[1];
}

/* 按状态栏实际字体测量宽度；超长时截断并加省略号，然后按文本宽度收窄右分区，
   使"字符 N | 已保存"稳定靠近右侧而不被裁切。 */
static void SetStatusBarRightText(const WCHAR *text) {
    if (!g_hStatusBar || !text) return;
    RECT rc;
    GetClientRect(g_hStatusBar, &rc);
    int width = rc.right - rc.left;
    if (width <= 10) width = DPIS(400);

    int parts[3];
    int rightWidth = 0;
    GetStatusBarParts(width, parts, &rightWidth);
    int maxWidth = rightWidth - DPIS(6);
    if (maxWidth < 20) maxWidth = 20;

    WCHAR fitted[512];
    HDC hdc = GetDC(g_hStatusBar);
    HGDIOBJ hOld = NULL;
    if (hdc) {
        HFONT font = (HFONT)SendMessageW(g_hStatusBar, WM_GETFONT, 0, 0);
        if (font) hOld = SelectObject(hdc, font);
    }
    SIZE sz = {0};
    int textLen = (int)wcslen(text);
    BOOL fits = (hdc && GetTextExtentPoint32W(hdc, text, textLen, &sz) &&
                 sz.cx <= maxWidth);
    if (fits) {
        wcsncpy_s(fitted, _countof(fitted), text, _TRUNCATE);
    } else if (hdc) {
        SIZE esz = {0};
        GetTextExtentPoint32W(hdc, L"…", 1, &esz);
        int limit = maxWidth - esz.cx;
        if (limit < 0) limit = 0;
        int n = 0;
        while (n < textLen && n < (int)_countof(fitted) - 1) {
            SIZE s = {0};
            GetTextExtentPoint32W(hdc, text, n + 1, &s);
            if (s.cx > limit) break;
            n++;
        }
        wcsncpy_s(fitted, _countof(fitted), text, n);
        fitted[n] = 0;
        wcscat_s(fitted, _countof(fitted), L"…");
    } else {
        wcsncpy_s(fitted, _countof(fitted), text, _TRUNCATE);
    }
    SIZE fsz = {0};
    if (hdc && GetTextExtentPoint32W(hdc, fitted, (int)wcslen(fitted), &fsz)) {
        int need = fsz.cx + DPIS(6);
        if (need > rightWidth) need = rightWidth;
        if (need < DPIS(40)) need = DPIS(40);
        parts[1] = width - DPIS(20) - need;
        if (parts[1] < parts[0]) parts[1] = parts[0];
    }
    if (hdc) {
        if (hOld) SelectObject(hdc, hOld);
        ReleaseDC(g_hStatusBar, hdc);
    }
    SendMessageW(g_hStatusBar, SB_SETPARTS, 3, (LPARAM)parts);
    SendMessageW(g_hStatusBar, SB_SETTEXTW, 2 | SBT_NOBORDERS, (LPARAM)fitted);
}

void UpdateStatusBar(const WCHAR *message) {
    if (!g_hStatusBar) return;
    if (!g_noteTotalCountValid) {
        UpdateNoteTotalCountCache();
    }
    int totalCount = g_noteTotalCount;
    int wordCount = 0;
    if (g_hEdit) {
        wordCount = GetWindowTextLengthW(g_hEdit);
    }

    WCHAR leftMsg[128];
    _snwprintf_s(leftMsg, _countof(leftMsg), _TRUNCATE, L"共 %d 条", totalCount);
    leftMsg[_countof(leftMsg) - 1] = L'\0';
    SendMessageW(g_hStatusBar, SB_SETTEXTW, 0 | SBT_NOBORDERS, (LPARAM)leftMsg);

    SendMessageW(g_hStatusBar, SB_SETTEXTW, 1 | SBT_NOBORDERS, (LPARAM)L"");

    WCHAR rightMsg[512];
    _snwprintf_s(rightMsg, _countof(rightMsg), _TRUNCATE,
                 L"字符 %d  |  %s", wordCount,
                 (message && wcslen(message) > 0) ? message : L"就绪");
    rightMsg[_countof(rightMsg) - 1] = L'\0';
    SetStatusBarRightText(rightMsg);
}

void UpdateWordCount(void) {
    if (!g_hStatusBar) return;
    
    int wordCount = 0;
    if (g_hEdit) {
        wordCount = GetWindowTextLengthW(g_hEdit);
    }
    
    WCHAR currentMsg[512] = {0};
    DWORD textInfo = (DWORD)SendMessageW(g_hStatusBar, SB_GETTEXTLENGTHW, 2, 0);
    if (LOWORD(textInfo) > 0 && LOWORD(textInfo) < _countof(currentMsg)) {
        SendMessageW(g_hStatusBar, SB_GETTEXTW, 2, (LPARAM)currentMsg);
    }

    WCHAR *sep = wcsstr(currentMsg, L"  |  ");
    if (sep) {
        WCHAR rightMsg[512];
        _snwprintf_s(rightMsg, _countof(rightMsg), _TRUNCATE, L"字符 %d  |  %s", wordCount, sep + 5);
        SetStatusBarRightText(rightMsg);
    } else {
        WCHAR rightMsg[512];
        _snwprintf_s(rightMsg, _countof(rightMsg), _TRUNCATE, L"字符 %d  |  %s", wordCount, L"就绪");
        SetStatusBarRightText(rightMsg);
    }
}
   
void UpdateSaveStateStatus(void) {
    if (!g_hStatusBar) return;
    if (g_currentNoteId == -1) {
        UpdateStatusBar(L"就绪");
    } else if (g_noteDirty) {
        UpdateStatusBar(L"修改中（注意保存）");
    } else {
        UpdateStatusBar(L"已保存");
    }
}

void MarkCurrentNoteDirty(void) {
    if (g_loadingNote) return;
    if (g_currentNoteId == -1) return;
    g_noteDirty = TRUE;
    UpdateSaveStateStatus();
}

void ShowMessage(HWND hwnd, const WCHAR *msg, const WCHAR *title, UINT type) {
    MessageBoxW(hwnd, msg, title, type);
}

// ==================== 危险扩展名检查 ====================
static BOOL IsDangerousExtension(const WCHAR *fileName) {
    static const WCHAR *dangerous[] = {
        L".exe", L".bat", L".cmd", L".scr", L".vbs",
        L".ps1", L".js",  L".com", L".pif", L".msi", L".hta", L".jar", NULL
    };
    if (!fileName || !*fileName) return FALSE;

    size_t nameLen = wcslen(fileName);
    while (nameLen > 0 &&
           (fileName[nameLen - 1] == L' ' || fileName[nameLen - 1] == L'.')) {
        nameLen--;
    }
    if (nameLen < 2) return FALSE;

    for (int i = 0; dangerous[i]; i++) {
        size_t extLen = wcslen(dangerous[i]);
        if (nameLen >= extLen &&
            _wcsicmp(fileName + nameLen - extLen, dangerous[i]) == 0) {
            return TRUE;
        }
    }
    return FALSE;
}

// ==================== 允许打开的文件扩展名白名单 ====================
static BOOL IsAllowedExtension(const WCHAR *fileName) {
    static const WCHAR *allowed[] = {
        L".txt", L".md",  L".log",  L".mhtml", L".xml",
        L".csv", L".png", L".jpg",  L".jpeg", L".gif",
        L".bmp", L".pdf", L".docx", L".xlsx", L".pptx",
        L".zip", L".7z",  L".rar",  L".html", L".css",
        L".doc",  L".xls",  L".ppt",    L".htm",  L".epub",
        L".xdf",  L".odt",  L".wps", L".rtf",  L".yaml",
        L".yml", L".json", L".mp3",  L".mp4",  NULL
    };
    if (!fileName || !*fileName) return FALSE;

    size_t nameLen = wcslen(fileName);
    while (nameLen > 0 &&
           (fileName[nameLen - 1] == L' ' || fileName[nameLen - 1] == L'.')) {
        nameLen--;
    }
    for (int i = 0; allowed[i]; i++) {
        size_t extLen = wcslen(allowed[i]);
        if (nameLen >= extLen &&
            _wcsicmp(fileName + nameLen - extLen, allowed[i]) == 0) {
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL IsValidFileName(const WCHAR *fileName) {
    if (!fileName || !*fileName) return FALSE;
    if (wcscmp(fileName, L".") == 0 || wcscmp(fileName, L"..") == 0) return FALSE;
    if (wcschr(fileName, L'\\') || wcschr(fileName, L'/') ||
        wcschr(fileName, L':') || wcschr(fileName, L'*') ||
        wcschr(fileName, L'?') || wcschr(fileName, L'"') ||
        wcschr(fileName, L'<') || wcschr(fileName, L'>') || wcschr(fileName, L'|')) {
        return FALSE;
    }
    return TRUE;
}

/* ==================== 附件相对路径校验 ====================
   链接里只可能出现两种形态：<文件名> 或 <一层子目录>/<文件名>。
   这是打开附件的第一道闸（第二道是句柄 + 最终路径前缀比对），所以规则比
   "能创建文件"更严：
     · 段内禁止 \ / : * ? " < > | 与控制字符；
     · 禁止 . 与 ..（防目录穿越）；
     · 禁止首尾空格与结尾的点 —— Win7 建目录/建文件时会静默裁掉，
       磁盘上的名字就会和链接里的名字不一致，表现为"刚建好却打不开"；
     · 目录段额外禁止保留设备名（CON/PRN/AUX/NUL/COM1-9/LPT1-9，含带扩展名形式）；
     · 段长与总长设上限，避开 Win7 无 longPathAware 时的 MAX_PATH 失败。 */
static BOOL IsReservedDeviceName(const WCHAR *seg, size_t len) {
    static const WCHAR *const kReserved[] = {
        L"CON", L"PRN", L"AUX", L"NUL",
        L"COM1", L"COM2", L"COM3", L"COM4", L"COM5",
        L"COM6", L"COM7", L"COM8", L"COM9",
        L"LPT1", L"LPT2", L"LPT3", L"LPT4", L"LPT5",
        L"LPT6", L"LPT7", L"LPT8", L"LPT9", NULL
    };
    if (!seg || len == 0) return FALSE;

    /* 保留名判定只看第一个点之前的部分：CON.txt 同样是保留名 */
    size_t baseLen = len;
    for (size_t i = 0; i < len; i++) {
        if (seg[i] == L'.') { baseLen = i; break; }
    }
    if (baseLen == 0 || baseLen > 4) return FALSE;

    for (int k = 0; kReserved[k]; k++) {
        size_t rlen = wcslen(kReserved[k]);
        if (rlen == baseLen && _wcsnicmp(seg, kReserved[k], baseLen) == 0) {
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL IsValidAttachmentSegment(const WCHAR *seg, size_t len, BOOL isDir) {
    size_t maxLen = isDir ? ATTACH_SEG_MAX_LEN : ATTACH_NAME_MAX_LEN;
    if (!seg || len == 0 || len > maxLen) return FALSE;
    if (seg[0] == L' ' || seg[len - 1] == L' ' || seg[len - 1] == L'.') return FALSE;

    for (size_t i = 0; i < len; i++) {
        WCHAR ch = seg[i];
        if (ch < 0x20 || ch == 0x7F) return FALSE;
        if (ch == L'\\' || ch == L'/' || ch == L':' || ch == L'*' ||
            ch == L'?' || ch == L'"' || ch == L'<' || ch == L'>' || ch == L'|') {
            return FALSE;
        }
    }

    if (len == 1 && seg[0] == L'.') return FALSE;
    if (len == 2 && seg[0] == L'.' && seg[1] == L'.') return FALSE;
    if (isDir && IsReservedDeviceName(seg, len)) return FALSE;
    return TRUE;
}

/* 裸目录名（不含分隔符），用于"新建文件夹"与插入前的目标目录校验。 */
static BOOL IsValidAttachmentSubDir(const WCHAR *dir) {
    if (!dir || !*dir) return FALSE;
    size_t len = wcslen(dir);
    if (len > ATTACH_SEG_MAX_LEN) return FALSE;
    if (wcschr(dir, L'/') || wcschr(dir, L'\\')) return FALSE;
    return IsValidAttachmentSegment(dir, len, TRUE);
}

/* Win7 没有 longPathAware：完整路径必须严格短于 MAX_PATH，否则 CreateFile /
   CopyFile 会直接失败且极难排查。这里按"程序目录 + \files + 子目录"的实际
   长度算出文件名还能用多少字符（已扣掉唯一后缀与 .blocked 的余量）。 */
static int AttachmentNameBudget(const WCHAR *exeDir, const WCHAR *relDir) {
    size_t used;

    if (!exeDir || !*exeDir) return 0;
    used = wcslen(exeDir) + 6;                       /* "\files" */
    if (relDir && *relDir) used += wcslen(relDir) + 1; /* "\" + 子目录名 */
    used += 1;                                        /* 文件名前的 "\" */
    used += ATTACH_PATH_SUFFIX_RESERVE;

    if (used + 8 >= MAX_PATH) return 0;               /* 连 8 个字符都不剩 */
    return (int)(MAX_PATH - used);
}

/* 把来源文件名整理成"落盘后磁盘名与链接名一定一致"的形式：
     · 控制字符直接丢弃，文件系统非法字符（\ / : * ? " < > |）换成下划线；
     · 去掉源名尾部与开头的空格、尾部的点（Win7 会静默裁掉尾部，导致刚建好却打不开）；
     · 保留设备名（CON/PRN/...）加下划线前缀；
     · 超过 maxLen 时保留扩展名、截短主名。
   扩展名从源名尾部单独提取：先整体清洗再截断的话，超长名字的扩展名会在
   清洗阶段就被缓冲截掉，危险扩展名拦截（IsDangerousExtension）会随之失效。
   返回 FALSE 表示清洗后没有可用字符。changedOut 用来告诉调用方"名字被改过"，
   必须在结果里如实告知用户。 */
static BOOL SanitizeAttachmentFileName(const WCHAR *src, int maxLen,
                                       WCHAR *out, size_t outCch,
                                       BOOL *changedOut) {
    WCHAR base[ATTACH_NAME_MAX_LEN + 8];
    WCHAR ext[ATTACH_NAME_MAX_LEN + 8];
    size_t baseLen = 0, extLen = 0;
    const WCHAR *end;
    const WCHAR *dot = NULL;
    const WCHAR *baseEnd;
    size_t extBudget, baseBudget;
    BOOL baseTruncated = FALSE;

    if (changedOut) *changedOut = FALSE;
    if (!src || !*src || !out || outCch < 2) return FALSE;
    if (maxLen > ATTACH_NAME_MAX_LEN) maxLen = ATTACH_NAME_MAX_LEN;
    if (maxLen < 8) return FALSE;
    if (outCch < (size_t)maxLen + 2) return FALSE;

    /* 源名尾部：空格与点会被系统静默裁掉，先按同一规则收口 */
    end = src + wcslen(src);
    while (end > src && (end[-1] == L' ' || end[-1] == L'.')) end--;
    if (end == src) return FALSE;

    /* 扩展名 = 最后一个点及其之后（点不能是第一个字符） */
    for (const WCHAR *p = end; p > src + 1; p--) {
        if (p[-1] == L'.') { dot = p - 1; break; }
    }
    baseEnd = dot ? dot : end;

    /* 扩展名：清洗 + 最多占预算的一半 */
    extBudget = (size_t)maxLen / 2;
    if (dot) {
        for (const WCHAR *p = dot; p < end; p++) {
            WCHAR ch = *p;
            if (ch < 0x20 || ch == 0x7F) continue;
            if (ch == L'\\' || ch == L'/' || ch == L':' || ch == L'*' ||
                ch == L'?' || ch == L'"' || ch == L'<' || ch == L'>' || ch == L'|') {
                ch = L'_';
            }
            if (extLen >= extBudget) break;
            ext[extLen++] = ch;
        }
        while (extLen > 0 && (ext[extLen - 1] == L' ' || ext[extLen - 1] == L'.')) extLen--;
    }
    ext[extLen] = 0;

    /* 主名：清洗 + 截到剩余预算 */
    baseBudget = (size_t)maxLen - extLen;
    if (baseBudget == 0) return FALSE;
    for (const WCHAR *p = src; p < baseEnd; p++) {
        WCHAR ch = *p;
        if (ch < 0x20 || ch == 0x7F) continue;
        if (ch == L'\\' || ch == L'/' || ch == L':' || ch == L'*' ||
            ch == L'?' || ch == L'"' || ch == L'<' || ch == L'>' || ch == L'|') {
            ch = L'_';
        }
        if (baseLen >= baseBudget) { baseTruncated = TRUE; break; }
        base[baseLen++] = ch;
    }

    /* 开头空格一律去掉（与链接名校验一致）；
       尾部空格/点只在发生截断时才去 —— 没截断就保持原样，避免无谓改名。 */
    {
        size_t s = 0;
        while (s < baseLen && base[s] == L' ') s++;
        if (s > 0) {
            memmove(base, base + s, (baseLen - s) * sizeof(WCHAR));
            baseLen -= s;
        }
        if (baseTruncated) {
            while (baseLen > 0 && (base[baseLen - 1] == L' ' || base[baseLen - 1] == L'.')) {
                baseLen--;
            }
        }
        base[baseLen] = 0;
    }
    if (baseLen == 0) return FALSE;

    /* 保留设备名：加下划线前缀（预算不够就先把主名截掉一个字符） */
    if (IsReservedDeviceName(base, baseLen)) {
        if (baseLen + extLen + 1 > (size_t)maxLen) {
            if (baseLen <= 1) return FALSE;
            baseLen--;
            base[baseLen] = 0;
        }
        memmove(base + 1, base, baseLen * sizeof(WCHAR));
        base[0] = L'_';
        baseLen++;
        base[baseLen] = 0;
    }

    if (baseLen + extLen + 1 > outCch) return FALSE;
    memcpy(out, base, baseLen * sizeof(WCHAR));
    if (extLen > 0) memcpy(out + baseLen, ext, extLen * sizeof(WCHAR));
    out[baseLen + extLen] = 0;

    if (changedOut && wcscmp(out, src) != 0) *changedOut = TRUE;
    return TRUE;
}

/* 允许 "<文件名>" 或 "<子目录>/<文件名>"；其余（含两层及以上、绝对路径、
   含盘符或反斜杠的形式）一律拒绝。 */
static BOOL IsValidAttachmentRelPath(const WCHAR *rel) {
    if (!rel || !*rel) return FALSE;

    size_t len = wcslen(rel);
    if (len > ATTACH_REL_MAX_LEN) return FALSE;

    const WCHAR *slash = wcschr(rel, L'/');
    if (!slash) {
        return IsValidAttachmentSegment(rel, len, FALSE);
    }
    if (wcschr(slash + 1, L'/')) return FALSE;   /* 只允许一层子目录 */

    size_t dirLen = (size_t)(slash - rel);
    size_t nameLen = len - dirLen - 1;
    if (!IsValidAttachmentSegment(rel, dirLen, TRUE)) return FALSE;
    return IsValidAttachmentSegment(slash + 1, nameLen, FALSE);
}

/* 取相对路径里的文件名（最后一个 '/' 之后）；无 '/' 时就是整串。 */
static const WCHAR *AttachmentRelFileName(const WCHAR *rel) {
    if (!rel) return NULL;
    const WCHAR *slash = wcsrchr(rel, L'/');
    return slash ? slash + 1 : rel;
}

static BOOL CanInsertFileIntoCurrentNote(BOOL showMessage) {
    sqlite3_stmt *stmt = NULL;
    int readOnly = 0;
    int encrypted = 0;
    BOOL found = FALSE;

    if (!g_db || g_currentNoteId < 0) return FALSE;
    if (sqlite3_prepare_v2(g_db,
            "SELECT read_only, encrypted FROM notes WHERE id = ?;",
            -1, &stmt, NULL) != SQLITE_OK) {
        return FALSE;
    }

    sqlite3_bind_int(stmt, 1, g_currentNoteId);
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        found = TRUE;
        readOnly = sqlite3_column_int(stmt, 0);
        encrypted = sqlite3_column_int(stmt, 1);
    }
    sqlite3_finalize(stmt);

    if (!found) return FALSE;
    if (readOnly || encrypted) {
        if (showMessage) {
            MessageBoxW(g_hMainWnd,
                readOnly
                    ? L"当前笔记为只读状态，无法插入文件。"
                    : L"当前笔记尚未解密，无法插入文件。",
                L"无法插入", MB_ICONINFORMATION);
        }
        return FALSE;
    }
    return TRUE;
}

static BOOL BuildUniqueAttachmentPath(const WCHAR *filesDir,
                                      const WCHAR *originalName,
                                      BOOL blocked,
                                      WCHAR *storedName,
                                      size_t storedNameCch,
                                      WCHAR *destPath,
                                      size_t destPathCch) {
    if (!filesDir || !originalName || !storedName || !destPath) return FALSE;

    for (int suffix = 0; suffix <= 9999; suffix++) {
        BOOL nameOk;
        if (suffix == 0) {
            /* wcscpy_s 成功返回 0、失败返回非 0（正值），不能用 < 0 判错 */
            nameOk = (wcscpy_s(storedName, storedNameCch, originalName) == 0);
        } else {
            const WCHAR *dot = wcsrchr(originalName, L'.');
            size_t baseLen = dot ? (size_t)(dot - originalName) : wcslen(originalName);
            const WCHAR *extension = dot ? dot : L"";
            int nameResult = _snwprintf_s(storedName, storedNameCch, _TRUNCATE,
                                          L"%.*ls (%d)%ls", (int)baseLen,
                                          originalName, suffix, extension);
            nameOk = (nameResult >= 0);
        }
        if (!nameOk) return FALSE;

        int pathResult = _snwprintf_s(destPath, destPathCch, _TRUNCATE,
                                      L"%ls\\%ls%ls", filesDir, storedName,
                                      blocked ? L".blocked" : L"");
        if (pathResult < 0) return FALSE;

        if (GetFileAttributesW(destPath) == INVALID_FILE_ATTRIBUTES) {
            return TRUE;
        }
    }
    return FALSE;
}

static void TrimSpacesInPlace(WCHAR *s) {
    WCHAR *start;
    WCHAR *end;
    if (!s) return;

    start = s;
    while (*start == L' ' || *start == L'\t' || *start == L'\r' || *start == L'\n') {
        start++;
    }
    if (start != s) {
        memmove(s, start, (wcslen(start) + 1) * sizeof(WCHAR));
    }

    end = s + wcslen(s);
    while (end > s) {
        WCHAR ch = *(end - 1);
        if (ch != L' ' && ch != L'\t' && ch != L'\r' && ch != L'\n') break;
        *(--end) = 0;
    }
}

static BOOL GetExeDir(WCHAR *exeDir, int exeDirCch) {
    WCHAR *lastSlash;
    if (!exeDir || exeDirCch <= 0) return FALSE;
    if (!GetModuleFileNameW(NULL, exeDir, exeDirCch)) return FALSE;
    lastSlash = wcsrchr(exeDir, L'\\');
    if (!lastSlash) return FALSE;
    *lastSlash = 0;
    return TRUE;
}

static int GetRichEditTextLength(HWND hEdit) {
    GETTEXTLENGTHEX gtl;
    ZeroMemory(&gtl, sizeof(gtl));
    gtl.flags = GTL_DEFAULT;
    gtl.codepage = 1200;
    return (int)SendMessage(hEdit, EM_GETTEXTLENGTHEX, (WPARAM)&gtl, 0);
}

static int FindPreviousRichEditBreak(HWND hEdit, int clickPos) {
    FINDTEXTEXW ft;
    LRESULT result;

    ZeroMemory(&ft, sizeof(ft));
    ft.chrg.cpMin = clickPos;
    ft.chrg.cpMax = 0;
    ft.lpstrText = L"\r";

    result = SendMessage(hEdit, EM_FINDTEXTEXW, 0, (LPARAM)&ft);
    if (result != -1) {
        return ft.chrgText.cpMin;
    }

    ZeroMemory(&ft, sizeof(ft));
    ft.chrg.cpMin = clickPos;
    ft.chrg.cpMax = 0;
    ft.lpstrText = L"\n";

    result = SendMessage(hEdit, EM_FINDTEXTEXW, 0, (LPARAM)&ft);
    if (result != -1) {
        return ft.chrgText.cpMin;
    }

    return -1;
}

static int FindNextRichEditBreak(HWND hEdit, int clickPos, int textLen) {
    FINDTEXTEXW ft;
    LRESULT result;

    ZeroMemory(&ft, sizeof(ft));
    ft.chrg.cpMin = clickPos;
    ft.chrg.cpMax = textLen;
    ft.lpstrText = L"\r";

    result = SendMessage(hEdit, EM_FINDTEXTEXW, FR_DOWN, (LPARAM)&ft);
    if (result != -1) {
        return ft.chrgText.cpMin;
    }

    ZeroMemory(&ft, sizeof(ft));
    ft.chrg.cpMin = clickPos;
    ft.chrg.cpMax = textLen;
    ft.lpstrText = L"\n";

    result = SendMessage(hEdit, EM_FINDTEXTEXW, FR_DOWN, (LPARAM)&ft);
    if (result != -1) {
        return ft.chrgText.cpMin;
    }

    return -1;
}

static BOOL ExtractRealTextLineAtClickEx(HWND hEdit, int clickPos, WCHAR *lineOut,
                                         int lineOutCch, int *lineStartOut) {
    int textLen;
    int prevBreak;
    int nextBreak;
    int lineStart;
    int lineEnd;
    int cpLen;
    TEXTRANGEW tr;

    if (lineStartOut) *lineStartOut = -1;
    if (!hEdit || !lineOut || lineOutCch <= 1) return FALSE;
    lineOut[0] = 0;

    textLen = GetRichEditTextLength(hEdit);
    if (textLen <= 0) return FALSE;

    if (clickPos < 0) return FALSE;
    if (clickPos >= textLen) clickPos = textLen - 1;

    prevBreak = FindPreviousRichEditBreak(hEdit, clickPos);
    nextBreak = FindNextRichEditBreak(hEdit, clickPos, textLen);

    lineStart = (prevBreak >= 0) ? (prevBreak + 1) : 0;
    lineEnd = (nextBreak >= 0) ? nextBreak : textLen;

    if (lineStart < 0) lineStart = 0;
    if (lineEnd > textLen) lineEnd = textLen;
    if (lineStart >= lineEnd) return FALSE;

    cpLen = lineEnd - lineStart;
    if (cpLen <= 0 || cpLen >= lineOutCch) {
        return FALSE;
    }

    ZeroMemory(&tr, sizeof(tr));
    tr.chrg.cpMin = lineStart;
    tr.chrg.cpMax = lineEnd;
    tr.lpstrText = lineOut;

    SendMessage(hEdit, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
    lineOut[lineOutCch - 1] = 0;

    if (lineOut[0] == 0) return FALSE;
    if (lineStartOut) *lineStartOut = lineStart;
    return TRUE;
}

static BOOL ExtractRealTextLineAtClick(HWND hEdit, int clickPos, WCHAR *lineOut, int lineOutCch) {
    return ExtractRealTextLineAtClickEx(hEdit, clickPos, lineOut, lineOutCch, NULL);
}

// ==================== 方括号内部链接 [笔记标题] ====================
/* 正文中写成 [其他笔记标题] 的片段用黑红色显示，双击跳转到该标题的笔记。
   识别规则（刻意收紧，避免把普通方括号文本误当链接）：
     · 必须在同一行内成对出现 [ 与 ]，中间不含 [ ] 与换行；
     · 去掉首尾空格后的标题必须在当前库中精确存在；
     · 已带 CFE_LINK 的片段（现有蓝色 HYPERLINK 域链接）一律跳过，不覆盖；
     · 落在 RichEdit 隐藏域指令文本里的方括号不参与识别
       （EM_GETTEXTRANGE 会把 HYPERLINK "..." 域代码一并带出）。
   着色只改颜色（CFM_COLOR），不动字体/字号/粗斜体/下划线；
   着色期间用 g_applyingBracketLinkColor 屏蔽 EN_CHANGE 的"已修改"标记与重入，
   因此纯着色不会把笔记标脏、不会触发自动保存，下次打开会重新着色（自愈）。 */

#define BRACKET_LINK_COLOR       RGB(139, 0, 0)   /* 黑红 */
#define BRACKET_TITLE_MAX        255
#define BRACKET_LINE_MAX         65536
#define IDT_BRACKET_RECOLOR      995
#define BRACKET_RECOLOR_DELAY_MS 500
#define BRACKET_PAIRS_PER_LINE   64
#define BRACKET_COLOR_SCAN_MAX   400000   /* 超长笔记不做自动逐行着色，避免编辑卡顿 */

static BOOL g_applyingBracketLinkColor = FALSE;

typedef struct {
    int openCp;                      /* '[' 的字符位置 */
    int closeCp;                     /* ']' 的字符位置 */
    WCHAR title[BRACKET_TITLE_MAX + 1];
} BracketPair;

/* RichEdit 内部占位字符（域边界等），不参与识别 */
static BOOL BracketIsHiddenMarker(WCHAR ch) {
    return (ch >= 0xFDD0 && ch <= 0xFDEF) || ch == 0xFFFE || ch == 0xFFFF;
}

/* 若 raw[i] 处是 HYPERLINK 域指令起点，返回指令结束后的下标；否则返回 -1 */
static int BracketSkipFieldInstruction(const WCHAR *raw, int rawLen, int i) {
    static const WCHAR marker[] = L"HYPERLINK \"";
    const int markerLen = 11;   /* 含开引号 */
    if (!raw || i < 0 || i + markerLen > rawLen) return -1;
    if (wcsncmp(raw + i, marker, markerLen) != 0) return -1;
    if (wcsncmp(raw + i + markerLen, L"snowlite://", 11) != 0) return -1;
    int j = i + markerLen;
    while (j < rawLen && raw[j] != L'"') j++;
    if (j >= rawLen) return rawLen;   /* 未闭合：按到行尾处理 */
    return j + 1;
}

/* 枚举一行原始文本中的所有 [标题] 候选，返回个数（最多 maxPairs） */
static int BracketCollectPairs(const WCHAR *raw, int rawLen, int lineStart,
                               BracketPair *pairs, int maxPairs) {
    int count = 0;
    int i = 0;

    if (!raw || !pairs || maxPairs <= 0) return 0;

    while (i < rawLen && count < maxPairs) {
        int skip = BracketSkipFieldInstruction(raw, rawLen, i);
        if (skip >= 0) { i = skip; continue; }

        WCHAR ch = raw[i];
        if (BracketIsHiddenMarker(ch) || ch != L'[') { i++; continue; }

        int j = i + 1;
        int titleLen = 0;
        BOOL valid = TRUE;
        BOOL sawHidden = FALSE;
        WCHAR title[BRACKET_TITLE_MAX + 1];

        while (j < rawLen) {
            int fj = BracketSkipFieldInstruction(raw, rawLen, j);
            if (fj >= 0) { sawHidden = TRUE; j = fj; continue; }

            WCHAR c = raw[j];
            if (BracketIsHiddenMarker(c)) { sawHidden = TRUE; j++; continue; }
            if (c == L'[' || c == L'\r' || c == L'\n') { valid = FALSE; break; }
            if (c == L']') break;
            if (titleLen >= BRACKET_TITLE_MAX) { valid = FALSE; break; }
            title[titleLen++] = c;
            j++;
        }

        if (valid && !sawHidden && j < rawLen && raw[j] == L']') {
            title[titleLen] = 0;
            TrimSpacesInPlace(title);
            if (title[0] != 0) {
                pairs[count].openCp = lineStart + i;
                pairs[count].closeCp = lineStart + j;
                wcsncpy_s(pairs[count].title, BRACKET_TITLE_MAX + 1, title, _TRUNCATE);
                count++;
            }
            i = j + 1;
        } else {
            i = (j > i) ? j : i + 1;
        }
    }
    return count;
}

/* 读取指定行的原始文本；长度与行长度不一致时放弃（存在未预期的隐藏内容） */
static BOOL BracketReadLineRaw(HWND hEdit, int lineIndex, int *lineStartOut,
                               WCHAR **rawOut, int *rawLenOut) {
    if (!hEdit || !rawOut) return FALSE;
    *rawOut = NULL;
    if (rawLenOut) *rawLenOut = 0;

    int lineStart = (int)SendMessageW(hEdit, EM_LINEINDEX, lineIndex, 0);
    if (lineStart < 0) return FALSE;
    int lineLen = (int)SendMessageW(hEdit, EM_LINELENGTH, lineStart, 0);
    if (lineLen < 0 || lineLen > BRACKET_LINE_MAX) return FALSE;

    if (lineStartOut) *lineStartOut = lineStart;
    if (lineLen == 0) return TRUE;   /* 空行：无候选 */

    WCHAR *raw = (WCHAR*)malloc(((size_t)lineLen + 1) * sizeof(WCHAR));
    if (!raw) return FALSE;

    TEXTRANGEW tr;
    ZeroMemory(&tr, sizeof(tr));
    tr.chrg.cpMin = lineStart;
    tr.chrg.cpMax = lineStart + lineLen;
    tr.lpstrText = raw;
    int got = (int)SendMessageW(hEdit, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
    if (got != lineLen) {
        free(raw);
        return FALSE;
    }
    raw[lineLen] = 0;

    *rawOut = raw;
    if (rawLenOut) *rawLenOut = lineLen;
    return TRUE;
}

/* 标题精确查库，返回笔记 id；不存在返回 -1 */
static int BracketLookupNoteId(const WCHAR *title) {
    if (!g_db || !title || !*title) return -1;

    char *utf8 = WideToUTF8(title);
    if (!utf8) return -1;

    int noteId = -1;
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(g_db,
            "SELECT id FROM notes WHERE title = ? ORDER BY id LIMIT 1;",
            -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, utf8, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW) noteId = sqlite3_column_int(stmt, 0);
        sqlite3_finalize(stmt);
    }
    free(utf8);
    return noteId;
}

/* 选中区间并读取其字符格式；返回后选区停留在该区间（调用方负责恢复） */
static void BracketSelectAndGetFormat(HWND hEdit, int cpMin, int cpMax,
                                      CHARFORMAT2W *cfOut) {
    CHARRANGE range = {cpMin, cpMax};
    SendMessageW(hEdit, EM_EXSETSEL, 0, (LPARAM)&range);
    ZeroMemory(cfOut, sizeof(*cfOut));
    cfOut->cbSize = sizeof(*cfOut);
    SendMessageW(hEdit, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)cfOut);
}

static BOOL BracketIsOurColor(const CHARFORMAT2W *cf) {
    return cf &&
           (cf->dwMask & CFM_COLOR) &&
           !(cf->dwEffects & CFE_AUTOCOLOR) &&
           cf->crTextColor == BRACKET_LINK_COLOR;
}

static BOOL BracketHasLinkEffect(const CHARFORMAT2W *cf) {
    return cf && (cf->dwMask & CFM_LINK) && (cf->dwEffects & CFE_LINK);
}

/* 扫描全文，把可解析的 [标题] 染成黑红；标题已不存在的旧着色还原为自动色。
   全程保存/恢复选区与滚动位置，着色本身不产生"已修改"状态。 */
static void ApplyBracketLinkColors(HWND hEdit) {
    if (!hEdit || !g_db) return;
    if (g_applyingBracketLinkColor) return;
    if (GetRichEditTextLength(hEdit) > BRACKET_COLOR_SCAN_MAX) return;

    int lineCount = (int)SendMessageW(hEdit, EM_GETLINECOUNT, 0, 0);
    if (lineCount <= 0) return;

    CHARRANGE savedSel = {0, 0};
    SendMessageW(hEdit, EM_EXGETSEL, 0, (LPARAM)&savedSel);
    POINT savedScroll = {0, 0};
    SendMessageW(hEdit, EM_GETSCROLLPOS, 0, (LPARAM)&savedScroll);

    SendMessageW(hEdit, WM_SETREDRAW, FALSE, 0);
    g_applyingBracketLinkColor = TRUE;

    BracketPair pairs[BRACKET_PAIRS_PER_LINE];
    for (int ln = 0; ln < lineCount; ln++) {
        int lineStart = 0;
        int rawLen = 0;
        WCHAR *raw = NULL;
        if (!BracketReadLineRaw(hEdit, ln, &lineStart, &raw, &rawLen)) continue;

        int n = BracketCollectPairs(raw, rawLen, lineStart,
                                    pairs, BRACKET_PAIRS_PER_LINE);
        free(raw);

        for (int k = 0; k < n; k++) {
            CHARFORMAT2W cf;
            BracketSelectAndGetFormat(hEdit, pairs[k].openCp,
                                     pairs[k].closeCp + 1, &cf);
            if (BracketHasLinkEffect(&cf)) continue;   /* 已有蓝色域链接，不覆盖 */

            BOOL isOurs = BracketIsOurColor(&cf);
            int noteId = BracketLookupNoteId(pairs[k].title);

            CHARFORMAT2W set;
            ZeroMemory(&set, sizeof(set));
            set.cbSize = sizeof(set);
            set.dwMask = CFM_COLOR;

            if (noteId >= 0) {
                if (isOurs) continue;                  /* 已是黑红，无需重复设置 */
                set.dwEffects = 0;
                set.crTextColor = BRACKET_LINK_COLOR;
                SendMessageW(hEdit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&set);
            } else if (isOurs) {
                /* 目标笔记已改名/删除：撤销本功能此前染上的黑红，保持"黑红=可跳转" */
                set.dwEffects = CFE_AUTOCOLOR;
                SendMessageW(hEdit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&set);
            }
        }
    }

    g_applyingBracketLinkColor = FALSE;
    SendMessageW(hEdit, WM_SETREDRAW, TRUE, 0);
    SendMessageW(hEdit, EM_EXSETSEL, 0, (LPARAM)&savedSel);
    SendMessageW(hEdit, EM_SETSCROLLPOS, 0, (LPARAM)&savedScroll);
    RedrawWindow(hEdit, NULL, NULL,
                 RDW_INVALIDATE | RDW_UPDATENOW | RDW_FRAME | RDW_ERASE);
}

/* 编辑后去抖重着色 */
static void ScheduleBracketRecolor(void) {
    if (!g_hMainWnd || !g_hEdit) return;
    KillTimer(g_hMainWnd, IDT_BRACKET_RECOLOR);
    SetTimer(g_hMainWnd, IDT_BRACKET_RECOLOR, BRACKET_RECOLOR_DELAY_MS, NULL);
}

/* 双击命中 [标题] 时跳转到目标笔记；未命中或标题不存在返回 FALSE（保持默认双击行为） */
static BOOL TryOpenBracketLinkAt(HWND hEdit, int charPos) {
    if (!hEdit || !g_db || charPos < 0) return FALSE;

    int lineIndex = (int)SendMessageW(hEdit, EM_EXLINEFROMCHAR, 0, charPos);
    if (lineIndex < 0) return FALSE;

    int lineStart = 0;
    int rawLen = 0;
    WCHAR *raw = NULL;
    if (!BracketReadLineRaw(hEdit, lineIndex, &lineStart, &raw, &rawLen)) {
        return FALSE;
    }

    BracketPair pairs[BRACKET_PAIRS_PER_LINE];
    int n = BracketCollectPairs(raw, rawLen, lineStart,
                                pairs, BRACKET_PAIRS_PER_LINE);
    free(raw);

    for (int k = 0; k < n; k++) {
        if (charPos < pairs[k].openCp || charPos > pairs[k].closeCp) continue;

        /* 蓝色域链接的单击导航由 EN_LINK 负责，这里不抢 */
        CHARRANGE savedSel = {0, 0};
        SendMessageW(hEdit, EM_EXGETSEL, 0, (LPARAM)&savedSel);
        CHARFORMAT2W cf;
        BracketSelectAndGetFormat(hEdit, pairs[k].openCp,
                                  pairs[k].closeCp + 1, &cf);
        SendMessageW(hEdit, EM_EXSETSEL, 0, (LPARAM)&savedSel);
        if (BracketHasLinkEffect(&cf)) return FALSE;

        int noteId = BracketLookupNoteId(pairs[k].title);
        if (noteId < 0) {
            /* 标题不存在的方括号不是链接（也不会被染色），保持默认双击行为，
               不弹提示：否则正文里普通的 [1]、[注] 双击都会跳出噪音。 */
            return FALSE;
        }

        wcscpy_s(g_intLinkOpenTitle, _countof(g_intLinkOpenTitle), pairs[k].title);
        PostMessageW(g_hMainWnd, WM_OPEN_INTLINK, (WPARAM)noteId, (LPARAM)g_dbGeneration);
        return TRUE;
    }
    return FALSE;
}

/* 打开并校验附件。rel 必须是"文件名"或"一层子目录/文件名"（相对 files 根）。
   校验链（任何一步不过就整体拒绝，绝不因回退而放宽）：
     1) 相对路径规则：挡目录穿越、绝对路径、盘符、反斜杠、超长；
     2) files 根句柄：必须是真实目录且不是 reparse 点（junction / 符号链接）；
     3) 子目录句柄（若有）：同样必须是真实目录且不是 reparse 点；
     4) 文件句柄：必须是普通文件且不是 reparse 点；
     5) 最终路径前缀比对：解析后的真实路径必须落在 files 根之内。
   三把句柄都交给调用方，用完即关，避免"校验通过后被换成链接"的窗口。 */
static BOOL OpenValidatedAttachmentFile(
    const WCHAR *exeDir,
    const WCHAR *rel,
    WCHAR *pathOut,
    size_t pathOutCch,
    HANDLE *rootHandleOut,
    HANDLE *subDirHandleOut,
    HANDLE *fileHandleOut)
{
    WCHAR filesDir[MAX_PATH * 2] = {0};
    WCHAR subDirPath[MAX_PATH * 3] = {0};
    WCHAR relWin[ATTACH_REL_MAX_CCH] = {0};
    WCHAR finalDir[MAX_PATH * 4] = {0};
    WCHAR finalFile[MAX_PATH * 4] = {0};
    HANDLE rootHandle = INVALID_HANDLE_VALUE;
    HANDLE subDirHandle = INVALID_HANDLE_VALUE;
    HANDLE fileHandle = INVALID_HANDLE_VALUE;
    BY_HANDLE_FILE_INFORMATION rootInfo = {0};
    BY_HANDLE_FILE_INFORMATION subInfo = {0};
    BY_HANDLE_FILE_INFORMATION fileInfo = {0};
    DWORD error = ERROR_SUCCESS;

    if (!exeDir || !rel || !pathOut || pathOutCch == 0 ||
        !rootHandleOut || !subDirHandleOut || !fileHandleOut) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    pathOut[0] = L'\0';
    *rootHandleOut = INVALID_HANDLE_VALUE;
    *subDirHandleOut = INVALID_HANDLE_VALUE;
    *fileHandleOut = INVALID_HANDLE_VALUE;

    if (!IsValidAttachmentRelPath(rel)) {
        SetLastError(ERROR_INVALID_NAME);
        return FALSE;
    }

    /* 相对路径用 '/' 分隔，落盘时换成 '\' */
    if (wcscpy_s(relWin, _countof(relWin), rel) != 0) {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return FALSE;
    }
    for (WCHAR *p = relWin; *p; p++) {
        if (*p == L'/') *p = L'\\';
    }

    if (_snwprintf_s(filesDir, _countof(filesDir), _TRUNCATE,
                     L"%ls\\files", exeDir) < 0 ||
        _snwprintf_s(pathOut, pathOutCch, _TRUNCATE,
                     L"%ls\\%ls", filesDir, relWin) < 0) {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return FALSE;
    }

    /* Win7 无 longPathAware：完整路径达到 MAX_PATH 就一定失败，提前拒绝，
       免得用户看到"文件不存在"这种误导性提示。 */
    if (wcslen(pathOut) >= MAX_PATH) {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return FALSE;
    }

    /* 有子目录时单独准备它的路径，交给下面单独校验 */
    {
        const WCHAR *slash = wcschr(rel, L'/');
        if (slash) {
            size_t dirLen = (size_t)(slash - rel);
            WCHAR dirName[ATTACH_SEG_MAX_LEN + 1] = {0};
            if (dirLen >= _countof(dirName)) {
                SetLastError(ERROR_FILENAME_EXCED_RANGE);
                return FALSE;
            }
            memcpy(dirName, rel, dirLen * sizeof(WCHAR));
            dirName[dirLen] = 0;
            if (_snwprintf_s(subDirPath, _countof(subDirPath), _TRUNCATE,
                             L"%ls\\%ls", filesDir, dirName) < 0) {
                SetLastError(ERROR_FILENAME_EXCED_RANGE);
                return FALSE;
            }
        }
    }

    rootHandle = CreateFileW(
        filesDir, FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
        NULL);
    if (rootHandle == INVALID_HANDLE_VALUE) {
        return FALSE;
    }

    if (!GetFileInformationByHandle(rootHandle, &rootInfo)) {
        error = GetLastError();
        goto fail;
    }
    if (!(rootInfo.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (rootInfo.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        error = ERROR_ACCESS_DENIED;
        goto fail;
    }

    if (subDirPath[0]) {
        subDirHandle = CreateFileW(
            subDirPath, FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            NULL, OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
            NULL);
        if (subDirHandle == INVALID_HANDLE_VALUE) {
            error = GetLastError();
            goto fail;
        }
        if (!GetFileInformationByHandle(subDirHandle, &subInfo)) {
            error = GetLastError();
            goto fail;
        }
        if (!(subInfo.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (subInfo.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            error = ERROR_ACCESS_DENIED;
            goto fail;
        }
    }

    fileHandle = CreateFileW(
        pathOut, FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT,
        NULL);
    if (fileHandle == INVALID_HANDLE_VALUE) {
        error = GetLastError();
        goto fail;
    }

    if (!GetFileInformationByHandle(fileHandle, &fileInfo)) {
        error = GetLastError();
        goto fail;
    }
    if ((fileInfo.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (fileInfo.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        error = ERROR_ACCESS_DENIED;
        goto fail;
    }

    DWORD finalDirLen = GetFinalPathNameByHandleW(
        rootHandle, finalDir, _countof(finalDir), 0);
    DWORD finalFileLen = GetFinalPathNameByHandleW(
        fileHandle, finalFile, _countof(finalFile), 0);
    if (finalDirLen == 0 || finalDirLen >= _countof(finalDir) ||
        finalFileLen == 0 || finalFileLen >= _countof(finalFile)) {
        error = GetLastError();
        if (error == ERROR_SUCCESS) error = ERROR_FILENAME_EXCED_RANGE;
        goto fail;
    }

    while (finalDirLen > 0 && finalDir[finalDirLen - 1] == L'\\') {
        finalDir[--finalDirLen] = L'\0';
    }
    if (finalFileLen <= finalDirLen ||
        _wcsnicmp(finalFile, finalDir, finalDirLen) != 0 ||
        finalFile[finalDirLen] != L'\\') {
        error = ERROR_ACCESS_DENIED;
        goto fail;
    }

    *rootHandleOut = rootHandle;
    *subDirHandleOut = subDirHandle;
    *fileHandleOut = fileHandle;
    return TRUE;

fail:
    if (fileHandle != INVALID_HANDLE_VALUE) CloseHandle(fileHandle);
    if (subDirHandle != INVALID_HANDLE_VALUE) CloseHandle(subDirHandle);
    CloseHandle(rootHandle);
    SetLastError(error);
    return FALSE;
}

static void CloseAttachmentHandles(HANDLE rootHandle, HANDLE subDirHandle,
                                   HANDLE fileHandle) {
    if (fileHandle != INVALID_HANDLE_VALUE) CloseHandle(fileHandle);
    if (subDirHandle != INVALID_HANDLE_VALUE) CloseHandle(subDirHandle);
    if (rootHandle != INVALID_HANDLE_VALUE) CloseHandle(rootHandle);
}


/* 附件打开结果：区分"已处理（含已提示）"与"文件不存在，可换名字再试"。 */
typedef enum {
    ATTACH_OPEN_HANDLED,       /* 已打开，或已给出提示（安全拦截/打开失败） */
    ATTACH_OPEN_NOT_FOUND,     /* 名字合法但 files 里没有这个文件 */
    ATTACH_OPEN_BAD_NAME,      /* 名字非法/外部路径，不应再试 */
    ATTACH_OPEN_BLOCKED_EXT    /* 扩展名不在白名单：先试另一个名字，都不行再弹安全提示 */
} AttachOpenResult;

/* 按给定相对路径尝试打开附件；不弹"文件不存在"提示（由调用方决定是否换下一个候选）。
   安全校验与扩展名白名单保持不变，绝不因回退而放宽。 */
static AttachOpenResult TryOpenAttachmentQuiet(const WCHAR *rel) {
    if (!rel || !*rel) return ATTACH_OPEN_BAD_NAME;
    if (!IsValidAttachmentRelPath(rel)) return ATTACH_OPEN_BAD_NAME;

    const WCHAR *fileName = AttachmentRelFileName(rel);

    /* 扩展名不在白名单时不能立刻弹窗并终止：用户把"显示的文件名"改成了
       没有扩展名（或白名单外的扩展名）时，真正的文件可能挂在域指令那一侧。
       这里先记为"被扩展名拦住"，由调用方试完其余候选再决定是否给安全提示。 */
    if (IsDangerousExtension(fileName) || !IsAllowedExtension(fileName)) {
        return ATTACH_OPEN_BLOCKED_EXT;
    }

    WCHAR exeDir[MAX_PATH];
    if (!GetExeDir(exeDir, MAX_PATH)) return ATTACH_OPEN_BAD_NAME;

    WCHAR attachmentPath[MAX_PATH * 2];
    HANDLE rootHandle = INVALID_HANDLE_VALUE;
    HANDLE subDirHandle = INVALID_HANDLE_VALUE;
    HANDLE fileHandle = INVALID_HANDLE_VALUE;
    if (!OpenValidatedAttachmentFile(
            exeDir, rel, attachmentPath, _countof(attachmentPath),
            &rootHandle, &subDirHandle, &fileHandle)) {
        DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ||
            error == ERROR_INVALID_NAME) {
            return ATTACH_OPEN_NOT_FOUND;
        }
        MessageBoxW(
            g_hMainWnd,
            L"无法确认文件位于安全的 files 目录内，已阻止打开。",
            L"安全警告", MB_ICONWARNING);
        return ATTACH_OPEN_HANDLED;
    }

    HINSTANCE result = ShellExecuteW(
        NULL, L"open", attachmentPath, NULL, NULL, SW_SHOWNORMAL);
    CloseAttachmentHandles(rootHandle, subDirHandle, fileHandle);
    if ((INT_PTR)result <= 32) {
        MessageBoxW(g_hMainWnd,
                    L"无法打开该文件，请检查文件关联或访问权限。",
                    L"打开失败", MB_ICONWARNING);
    }
    return ATTACH_OPEN_HANDLED;
}

/* 生成打开/定位/另存时的候选相对路径，顺序固定：
     ① 域目录 + 显示名  —— 保住"用户改了显示名也能打开"（Win7 修复依赖这条）
     ② 域指令原路径     —— 显示名被改坏时的兜底
     ③ 根目录 + 显示名  —— 兼容把文件放回 files 根的情况
   去重后返回候选个数（0 表示名字都非法）。 */
static int BuildAttachmentCandidates(const WCHAR *displayName,
                                     const WCHAR *fieldRelPath,
                                     WCHAR cand[ATTACH_CAND_MAX][ATTACH_REL_MAX_CCH],
                                     int maxCount) {
    int count = 0;
    WCHAR first[ATTACH_REL_MAX_CCH];
    const WCHAR *order[ATTACH_CAND_MAX];
    int orderCount = 0;

    if (!cand || maxCount <= 0) return 0;
    if (maxCount > ATTACH_CAND_MAX) maxCount = ATTACH_CAND_MAX;
    first[0] = 0;

    if (displayName && *displayName && IsValidFileName(displayName)) {
        const WCHAR *slash = (fieldRelPath && *fieldRelPath)
                             ? wcschr(fieldRelPath, L'/') : NULL;
        if (slash) {
            size_t dirLen = (size_t)(slash - fieldRelPath);
            size_t dispLen = wcslen(displayName);
            if (dirLen + 1 + dispLen < _countof(first)) {
                memcpy(first, fieldRelPath, dirLen * sizeof(WCHAR));
                first[dirLen] = L'/';
                if (wcscpy_s(first + dirLen + 1,
                             _countof(first) - dirLen - 1,
                             displayName) == 0) {
                    order[orderCount++] = first;
                }
            }
        } else if (wcscpy_s(first, _countof(first), displayName) == 0) {
            order[orderCount++] = first;
        }
    }

    if (fieldRelPath && *fieldRelPath) order[orderCount++] = fieldRelPath;
    /* 根目录兜底也只接受纯文件名：显示名里带分隔符一律不当作路径使用 */
    if (displayName && *displayName && IsValidFileName(displayName)) {
        order[orderCount++] = displayName;
    }

    for (int i = 0; i < orderCount && count < maxCount; i++) {
        if (!IsValidAttachmentRelPath(order[i])) continue;
        BOOL dup = FALSE;
        for (int k = 0; k < count; k++) {
            if (wcscmp(cand[k], order[i]) == 0) { dup = TRUE; break; }
        }
        if (dup) continue;
        if (wcscpy_s(cand[count], ATTACH_REL_MAX_CCH, order[i]) != 0) continue;
        count++;
    }
    return count;
}

/* 打开附件：按候选顺序逐个尝试；全部失败才提示。
   allowUrl 仅用于旧式 ">> http(s)://..." 行。 */
static BOOL OpenAttachmentWithFallback(const WCHAR *displayName,
                                       const WCHAR *fieldRelPath,
                                       BOOL allowUrl) {
    if (allowUrl) {
        const WCHAR *url = (fieldRelPath && *fieldRelPath) ? fieldRelPath : displayName;
        if (url && (_wcsnicmp(url, L"http://", 7) == 0 ||
                    _wcsnicmp(url, L"https://", 8) == 0)) {
            HINSTANCE result = ShellExecuteW(
                NULL, L"open", url, NULL, NULL, SW_SHOWNORMAL);
            if ((INT_PTR)result <= 32) {
                MessageBoxW(g_hMainWnd, L"无法打开该链接。",
                            L"打开失败", MB_ICONWARNING);
            }
            return TRUE;
        }
    }

    WCHAR cand[ATTACH_CAND_MAX][ATTACH_REL_MAX_CCH];
    int candCount = BuildAttachmentCandidates(displayName, fieldRelPath,
                                              cand, ATTACH_CAND_MAX);
    if (candCount == 0) return TRUE;   /* 名字非法：与旧行为一致，不弹窗 */

    AttachOpenResult rc = ATTACH_OPEN_NOT_FOUND;
    BOOL anyTried = FALSE;
    for (int i = 0; i < candCount; i++) {
        AttachOpenResult r = TryOpenAttachmentQuiet(cand[i]);
        if (r == ATTACH_OPEN_HANDLED) return TRUE;
        if (r == ATTACH_OPEN_BAD_NAME) continue;
        anyTried = TRUE;
        rc = r;   /* 后面的候选覆盖前面的结果，与旧"回退"语义一致 */
    }
    if (!anyTried) return TRUE;

    if (rc == ATTACH_OPEN_BLOCKED_EXT) {
        MessageBoxW(g_hMainWnd,
            L"该文件类型可能存在安全风险，已阻止直接打开。\n\n"
            L"如需使用，请手动到 files 目录找到文件后用其他程序打开。",
            L"安全警告", MB_ICONWARNING);
        return TRUE;
    }

    if (rc == ATTACH_OPEN_NOT_FOUND) {
        WCHAR msg[900];
        if (displayName && *displayName && fieldRelPath && *fieldRelPath &&
            wcscmp(displayName, fieldRelPath) != 0) {
            _snwprintf_s(msg, _countof(msg), _TRUNCATE,
                         L"在 files 目录中找不到：\n  显示名：%ls\n  链接路径：%ls\n\n"
                         L"文件可能已被移出 files 目录，或文件名与实际文件不一致。",
                         displayName, fieldRelPath);
        } else {
            _snwprintf_s(msg, _countof(msg), _TRUNCATE,
                         L"文件 \"%ls\" 不存在或已被移动。",
                         (displayName && *displayName) ? displayName
                                                       : (fieldRelPath ? fieldRelPath : L""));
        }
        msg[_countof(msg) - 1] = L'\0';
        MessageBoxW(g_hMainWnd, msg, L"无法打开文件", MB_ICONWARNING);
    }
    return TRUE;
}

/* 打开附件（或旧版 ">> http(s)://..." 行中的网址）。
   附件链接域与旧行解析共用这一份安全校验，绝不绕过目录与扩展名检查。 */
static BOOL OpenAttachmentByName(const WCHAR *name, BOOL allowUrl) {
    if (!name || !*name) return FALSE;
    return OpenAttachmentWithFallback(NULL, name, allowUrl);
}

/* 兼容旧版手写 ">> 文件名" / ">> http(s)://..." 行的双击与右键打开。
   新插入的附件使用 "» 文件名" 蓝色链接域，由 EN_LINK 单击打开，
   不经过这里，因此不会出现单击+双击重复打开。 */
static BOOL TryOpenInsertedFileLine(const WCHAR *line) {
    WCHAR buf[2048];
    WCHAR *marker;
    WCHAR *name;
    WCHAR *p;

    if (!line || !*line) return FALSE;

    wcsncpy(buf, line, 2047);
    buf[2047] = 0;

    marker = wcsstr(buf, L">>");
    if (!marker) return FALSE;

    for (p = buf; p < marker; p++) {
        if (*p != L' ' && *p != L'\t') return FALSE;
    }

    name = marker + 2;
    TrimSpacesInPlace(name);
    return OpenAttachmentByName(name, TRUE);
}

/* 只认行首唯一标记（» 或旧 >>），正文里偶然出现的 » / >> 不触发附件菜单。 */
static const WCHAR *FindAttachMarkInLine(const WCHAR *line, int *markLen) {
    static const WCHAR *const kMarks[] = { ATTACH_MARK, L">>" };
    if (!line) return NULL;
    for (int k = 0; k < (int)(sizeof(kMarks) / sizeof(kMarks[0])); k++) {
        const WCHAR *p = line;
        while (*p == L' ' || *p == L'\t') p++;
        int len = (int)wcslen(kMarks[k]);
        if (wcsncmp(p, kMarks[k], len) == 0) {
            if (markLen) *markLen = len;
            return p;
        }
    }
    return NULL;
}


/* 右键菜单点开时的点击位置（文档 cp）与该行起点，供按位置选域。
   只在附件菜单存活期间有效，菜单关闭后一律置 -1。 */
static int g_ctxClickPos = -1;
static int g_ctxLineStart = -1;

/* 右键菜单共用的名字解析：按点击位置取该域的显示名与域指令名。
   行内没有附件域（老式 ">> 文件名" 行）时返回 FALSE，由调用方走兼容解析。 */
static BOOL ResolveAttachmentNamesFromMenu(const WCHAR *line,
                                           WCHAR *displayOut, size_t displayCch,
                                           WCHAR *fieldOut, size_t fieldCch) {
    WCHAR f[MAX_PATH * 2], d[MAX_PATH * 2];
    int cpInLine = -1;

    if (displayOut && displayCch) displayOut[0] = 0;
    if (fieldOut && fieldCch) fieldOut[0] = 0;
    if (!line) return FALSE;

    if (g_ctxClickPos >= 0 && g_ctxLineStart >= 0) {
        cpInLine = g_ctxClickPos - g_ctxLineStart;
        if (cpInLine < 0) cpInLine = -1;
    }

    if (!ExtractAttachmentNamesInLine(line, cpInLine, f, _countof(f),
                                      d, _countof(d))) {
        return FALSE;
    }
    if (displayOut && displayCch && d[0] && IsValidFileName(d)) {
        wcscpy_s(displayOut, displayCch, d);
    }
    if (fieldOut && fieldCch && f[0] && IsValidAttachmentRelPath(f)) {
        wcscpy_s(fieldOut, fieldCch, f);
    }
    return (displayOut && displayOut[0]) || (fieldOut && fieldOut[0]);
}

/* 右键菜单「打开文件」：新 » 链接行走安全附件打开，旧 >> 行走兼容解析。 */
static BOOL OpenAttachmentLineFromMenu(const WCHAR *line) {
    WCHAR display[MAX_PATH * 2], field[MAX_PATH * 2];

    if (ResolveAttachmentNamesFromMenu(line, display, _countof(display),
                                       field, _countof(field))) {
        return OpenAttachmentWithFallback(display[0] ? display : NULL,
                                          field[0] ? field : NULL, FALSE);
    }
    /* 兼容旧式 ">> 文件名" / ">> http(s)://..." 行 */
    return TryOpenInsertedFileLine(line);
}

/* 在资源管理器中定位并选中附件（按候选顺序试）。
   路径必须先通过 OpenValidatedAttachmentFile 的安全校验（拒绝符号链接、
   越界路径与非普通文件），绝不把用户可控的名字直接拼给资源管理器。
   返回 TRUE 表示已成功定位（或已给出提示）。 */
static BOOL RevealAttachmentWithFallback(const WCHAR *displayName,
                                         const WCHAR *fieldRelPath) {
    WCHAR cand[ATTACH_CAND_MAX][ATTACH_REL_MAX_CCH];
    int candCount = BuildAttachmentCandidates(displayName, fieldRelPath,
                                              cand, ATTACH_CAND_MAX);

    for (int i = 0; i < candCount; i++) {
        WCHAR exeDir[MAX_PATH];
        WCHAR attachmentPath[MAX_PATH * 2];
        HANDLE rootHandle = INVALID_HANDLE_VALUE;
        HANDLE subDirHandle = INVALID_HANDLE_VALUE;
        HANDLE fileHandle = INVALID_HANDLE_VALUE;

        if (!GetExeDir(exeDir, MAX_PATH)) {
            MessageBoxW(g_hMainWnd, L"无法获取程序目录", L"打开失败", MB_ICONWARNING);
            return TRUE;
        }
        if (!OpenValidatedAttachmentFile(exeDir, cand[i], attachmentPath,
                                         _countof(attachmentPath),
                                         &rootHandle, &subDirHandle, &fileHandle)) {
            continue;   /* 换下一个候选 */
        }
        CloseAttachmentHandles(rootHandle, subDirHandle, fileHandle);

        PIDLIST_ABSOLUTE pidl = ILCreateFromPathW(attachmentPath);
        if (pidl) {
            HRESULT hr = SHOpenFolderAndSelectItems(pidl, 0, NULL, 0);
            ILFree(pidl);
            if (SUCCEEDED(hr)) return TRUE;
        }

        /* Win7 上 SHOpenFolderAndSelectItems 偶发失败：退到 explorer /select。
           attachmentPath 已通过安全校验，此处不再接受任何用户输入。 */
        {
            WCHAR selectArg[MAX_PATH * 2 + 32];
            if (_snwprintf_s(selectArg, _countof(selectArg), _TRUNCATE,
                             L"/select,\"%ls\"", attachmentPath) > 0) {
                if ((INT_PTR)ShellExecuteW(NULL, L"open", L"explorer.exe",
                                           selectArg, NULL, SW_SHOWNORMAL) > 32) {
                    return TRUE;
                }
            }
        }

        /* 兜底：至少把 files 目录打开 */
        {
            WCHAR filesDir[MAX_PATH * 2];
            if (_snwprintf_s(filesDir, _countof(filesDir), _TRUNCATE,
                             L"%ls\\files", exeDir) < 0) {
                return TRUE;
            }
            if ((INT_PTR)ShellExecuteW(NULL, L"open", filesDir, NULL, NULL,
                                       SW_SHOWNORMAL) <= 32) {
                MessageBoxW(g_hMainWnd, L"无法打开文件所在文件夹。",
                            L"打开失败", MB_ICONWARNING);
            }
            return TRUE;
        }
    }

    {
        WCHAR msg[900];
        if (displayName && *displayName && fieldRelPath && *fieldRelPath &&
            wcscmp(displayName, fieldRelPath) != 0) {
            _snwprintf_s(msg, _countof(msg), _TRUNCATE,
                         L"在 files 目录中找不到：\n  显示名：%ls\n  链接路径：%ls\n\n"
                         L"文件可能已被移出 files 目录，或文件名与实际文件不一致。",
                         displayName, fieldRelPath);
        } else {
            _snwprintf_s(msg, _countof(msg), _TRUNCATE,
                         L"文件 \"%ls\" 不存在或已被移动。",
                         (displayName && *displayName) ? displayName
                                                       : (fieldRelPath ? fieldRelPath : L""));
        }
        msg[_countof(msg) - 1] = L'\0';
        MessageBoxW(g_hMainWnd, msg, L"无法定位文件", MB_ICONWARNING);
    }
    return FALSE;
}

/* 右键菜单「打开文件所在文件夹」的行入口。 */
static BOOL RevealAttachmentLineFromMenu(const WCHAR *line) {
    WCHAR display[MAX_PATH * 2], field[MAX_PATH * 2];

    if (!ResolveAttachmentNamesFromMenu(line, display, _countof(display),
                                        field, _countof(field))) {
        MessageBoxW(g_hMainWnd,
                    L"这一行没有附件链接。\n\n"
                    L"如果这是旧版手写的 \">> 文件名\" 行，请改用「打开文件」。",
                    L"无法定位文件", MB_ICONWARNING);
        return FALSE;
    }
    return RevealAttachmentWithFallback(display[0] ? display : NULL,
                                        field[0] ? field : NULL);
}

/* ==================== 附件目标目录选择（导入时弹） ====================
   只列 files 根与它的一层子目录；"新建文件夹"也只建在 files 根下。
   结果通过 g_attachDirChoice / g_attachDirConfirmed 回传（与别名对话框同一套路）。
   全部用最基础的 Win32 接口（FindFirstFileW / CreateDirectoryW / 自建窗口），
   不引入 COM 与 IFileOpenDialog，Win7 上无任何新依赖。 */
#define ATTACH_DIR_LIST_MAX 256
#define ATTACH_META_KEY "attach_dir"

static WCHAR g_attachDirChoice[ATTACH_REL_MAX_CCH] = L"";
static BOOL g_attachDirConfirmed = FALSE;
static WCHAR g_attachDirList[ATTACH_DIR_LIST_MAX][ATTACH_SEG_MAX_LEN + 1];
static int g_attachDirListCount = 0;

/* OLE 拖放把文件列表与插入点交给主窗口异步处理（不在 Drop 回调里弹模态框）。 */
typedef struct AttachDropRequest {
    WCHAR *files;   /* 双 NUL 结尾的完整路径列表 */
    int cp;         /* 释放点对应的文档位置；-1 表示沿用当前光标 */
} AttachDropRequest;

static BOOL GetFilesRootDir(WCHAR *out, size_t outCch) {
    WCHAR exeDir[MAX_PATH];
    if (!out || outCch == 0) return FALSE;
    out[0] = 0;
    if (!GetExeDir(exeDir, MAX_PATH)) return FALSE;
    return _snwprintf_s(out, outCch, _TRUNCATE, L"%ls\\files", exeDir) >= 0;
}

/* 读上次使用的子目录（meta 表）；不合法或不存在则返回空串（= files 根）。 */
static void ReadAttachLastDir(WCHAR *out, size_t outCch) {
    sqlite3_stmt *stmt = NULL;

    if (!out || outCch == 0) return;
    out[0] = 0;
    if (!g_db) return;

    if (sqlite3_prepare_v2(g_db,
            "SELECT value FROM meta WHERE key = ?;", -1, &stmt, NULL) != SQLITE_OK) {
        if (stmt) sqlite3_finalize(stmt);
        return;
    }
    sqlite3_bind_text(stmt, 1, ATTACH_META_KEY, -1, SQLITE_STATIC);
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char *value = sqlite3_column_text(stmt, 0);
        if (value) {
            WCHAR wide[ATTACH_REL_MAX_CCH];
            UTF8ToWide((const char*)value, wide, _countof(wide));
            if (IsValidAttachmentSubDir(wide)) {
                wcscpy_s(out, outCch, wide);
            }
        }
    }
    sqlite3_finalize(stmt);
}

/* 记住（或清除）上次使用的子目录；relDir 为空表示"不记住 / 回到根"。 */
static void WriteAttachLastDir(const WCHAR *relDir) {
    sqlite3_stmt *stmt = NULL;

    if (!g_db) return;

    if (relDir && *relDir) {
        char *utf8 = WideToUTF8(relDir);
        if (!utf8) return;
        if (sqlite3_prepare_v2(g_db,
                "INSERT OR REPLACE INTO meta (key, value) VALUES (?, ?);",
                -1, &stmt, NULL) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, ATTACH_META_KEY, -1, SQLITE_STATIC);
            sqlite3_bind_text(stmt, 2, utf8, -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
        }
        if (stmt) sqlite3_finalize(stmt);
        free(utf8);
        return;
    }

    if (sqlite3_prepare_v2(g_db, "DELETE FROM meta WHERE key = ?;",
                           -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, ATTACH_META_KEY, -1, SQLITE_STATIC);
        sqlite3_step(stmt);
    }
    if (stmt) sqlite3_finalize(stmt);
}

/* 列出 files 下的一层子目录（跳过 reparse 点与名字不合规的目录），按名称排序。 */
static int EnumAttachSubDirs(void) {
    WCHAR filesDir[MAX_PATH * 2];
    WCHAR pattern[MAX_PATH * 2 + 8];
    WIN32_FIND_DATAW fd;
    HANDLE hFind;
    int count = 0;

    g_attachDirListCount = 0;
    if (!GetFilesRootDir(filesDir, _countof(filesDir))) return 0;
    if (_snwprintf_s(pattern, _countof(pattern), _TRUNCATE,
                     L"%ls\\*", filesDir) < 0) {
        return 0;
    }

    hFind = FindFirstFileW(pattern, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return 0;

    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        if (!IsValidAttachmentSubDir(fd.cFileName)) continue;
        if (count >= ATTACH_DIR_LIST_MAX) break;
        if (wcscpy_s(g_attachDirList[count], ATTACH_SEG_MAX_LEN + 1,
                     fd.cFileName) != 0) {
            continue;
        }
        count++;
    } while (FindNextFileW(hFind, &fd));

    FindClose(hFind);

    /* 简单插入排序：FindFirstFile 的返回顺序不保证，列表必须稳定 */
    for (int i = 1; i < count; i++) {
        WCHAR tmp[ATTACH_SEG_MAX_LEN + 1];
        if (wcscpy_s(tmp, _countof(tmp), g_attachDirList[i]) != 0) continue;
        int j = i - 1;
        while (j >= 0 && _wcsicmp(g_attachDirList[j], tmp) > 0) {
            wcscpy_s(g_attachDirList[j + 1], ATTACH_SEG_MAX_LEN + 1,
                     g_attachDirList[j]);
            j--;
        }
        wcscpy_s(g_attachDirList[j + 1], ATTACH_SEG_MAX_LEN + 1, tmp);
    }

    g_attachDirListCount = count;
    return count;
}

#define ID_ATTACH_DIR_LIST     2101
#define ID_ATTACH_DIR_NEW      2102
#define ID_ATTACH_DIR_EDIT     2103
#define ID_ATTACH_DIR_REMEMBER 2104

static void AttachDirFillList(HWND hDlg) {
    HWND hList = GetDlgItem(hDlg, ID_ATTACH_DIR_LIST);
    WCHAR last[ATTACH_REL_MAX_CCH];
    int sel = 0;
    int count;

    if (!hList) return;
    SendMessageW(hList, LB_RESETCONTENT, 0, 0);

    count = EnumAttachSubDirs();
    SendMessageW(hList, LB_ADDSTRING, 0, (LPARAM)L"files（根目录）");
    for (int i = 0; i < count; i++) {
        SendMessageW(hList, LB_ADDSTRING, 0, (LPARAM)g_attachDirList[i]);
    }

    ReadAttachLastDir(last, _countof(last));
    if (last[0]) {
        for (int i = 0; i < count; i++) {
            if (wcscmp(g_attachDirList[i], last) == 0) { sel = i + 1; break; }
        }
    }
    SendMessageW(hList, LB_SETCURSEL, (WPARAM)sel, 0);
}

static LRESULT CALLBACK AttachDirProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            HICON hIcon = LoadIconW(GetModuleHandle(NULL), MAKEINTRESOURCEW(100));
            HWND hLabel, hLabel2, hList, hNewLabel, hNewEdit, hNewButton, hRemember, hOk, hCancel;

            if (hIcon) {
                SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hIcon);
                SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hIcon);
            }

            /* 布局按客户区 410 x 336 设计；外框尺寸由 ChooseAttachmentDirModal
               用 AdjustWindowRectEx 反算，保证标题栏多高都不会裁掉控件。 */
            hLabel = CreateWindowW(
                L"STATIC", L"附件会复制到 files 目录下，请选择保存位置：",
                WS_CHILD | WS_VISIBLE, DPIS(12), DPIS(10), DPIS(386), DPIS(20),
                hwnd, NULL, NULL, NULL);

            hLabel2 = CreateWindowW(
                L"STATIC", L"只列出 files 根目录和它下面的一层文件夹",
                WS_CHILD | WS_VISIBLE, DPIS(12), DPIS(32), DPIS(386), DPIS(20),
                hwnd, NULL, NULL, NULL);

            hList = CreateWindowW(
                L"LISTBOX", L"",
                WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | LBS_NOTIFY,
                DPIS(12), DPIS(58), DPIS(386), DPIS(152),
                hwnd, (HMENU)ID_ATTACH_DIR_LIST, NULL, NULL);

            hNewLabel = CreateWindowW(
                L"STATIC", L"新建文件夹名：",
                WS_CHILD | WS_VISIBLE, DPIS(12), DPIS(220), DPIS(124), DPIS(22),
                hwnd, NULL, NULL, NULL);

            hNewEdit = CreateWindowW(
                L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                DPIS(138), DPIS(217), DPIS(148), DPIS(26),
                hwnd, (HMENU)ID_ATTACH_DIR_EDIT, NULL, NULL);

            hNewButton = CreateWindowW(
                L"BUTTON", L"新建文件夹", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                DPIS(294), DPIS(216), DPIS(104), DPIS(28),
                hwnd, (HMENU)ID_ATTACH_DIR_NEW, NULL, NULL);

            hRemember = CreateWindowW(
                L"BUTTON", L"记住此位置（下次默认选中）",
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                DPIS(12), DPIS(254), DPIS(386), DPIS(22),
                hwnd, (HMENU)ID_ATTACH_DIR_REMEMBER, NULL, NULL);
            SendMessageW(hRemember, BM_SETCHECK, BST_CHECKED, 0);

            hOk = CreateWindowW(
                L"BUTTON", L"确定", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                DPIS(118), DPIS(290), DPIS(90), DPIS(32),
                hwnd, (HMENU)IDOK, NULL, NULL);

            hCancel = CreateWindowW(
                L"BUTTON", L"取消", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                DPIS(222), DPIS(290), DPIS(90), DPIS(32),
                hwnd, (HMENU)IDCANCEL, NULL, NULL);

            if (g_hFontMain) {
                SendMessageW(hLabel, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessageW(hLabel2, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessageW(hList, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessageW(hNewLabel, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessageW(hNewEdit, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessageW(hNewButton, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessageW(hRemember, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessageW(hOk, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessageW(hCancel, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
            }

            AttachDirFillList(hwnd);
            SetFocus(hList);
            return 0;
        }

        case WM_COMMAND: {
            if (LOWORD(wParam) == IDOK) {
                HWND hList = GetDlgItem(hwnd, ID_ATTACH_DIR_LIST);
                HWND hRemember = GetDlgItem(hwnd, ID_ATTACH_DIR_REMEMBER);
                int sel = (int)SendMessageW(hList, LB_GETCURSEL, 0, 0);
                BOOL remember;

                if (sel == LB_ERR) sel = 0;
                g_attachDirChoice[0] = 0;
                if (sel > 0 && sel - 1 < g_attachDirListCount) {
                    wcscpy_s(g_attachDirChoice, _countof(g_attachDirChoice),
                             g_attachDirList[sel - 1]);
                }
                remember = (SendMessageW(hRemember, BM_GETCHECK, 0, 0) == BST_CHECKED);
                WriteAttachLastDir(remember ? g_attachDirChoice : NULL);
                g_attachDirConfirmed = TRUE;
                DestroyWindow(hwnd);
                return TRUE;
            }

            if (LOWORD(wParam) == IDCANCEL) {
                g_attachDirChoice[0] = 0;
                g_attachDirConfirmed = FALSE;
                DestroyWindow(hwnd);
                return TRUE;
            }

            if (LOWORD(wParam) == ID_ATTACH_DIR_NEW) {
                HWND hEdit = GetDlgItem(hwnd, ID_ATTACH_DIR_EDIT);
                HWND hList = GetDlgItem(hwnd, ID_ATTACH_DIR_LIST);
                WCHAR name[ATTACH_SEG_MAX_LEN + 2];
                WCHAR filesDir[MAX_PATH * 2];
                WCHAR full[MAX_PATH * 3];
                DWORD attr;

                GetWindowTextW(hEdit, name, _countof(name));
                TrimSpacesInPlace(name);

                if (!IsValidAttachmentSubDir(name)) {
                    MessageBoxW(hwnd,
                        L"文件夹名不合法。\n\n"
                        L"· 不能包含 \\ / : * ? \" < > | 与控制字符\n"
                        L"· 不能以空格开头，不能以空格或点结尾\n"
                        L"· 不能使用 CON、PRN、AUX、NUL、COM1-9、LPT1-9 等保留名\n"
                        L"· 长度不超过 100 个字符",
                        L"无法新建文件夹", MB_ICONWARNING);
                    SetFocus(hEdit);
                    return TRUE;
                }

                if (!GetFilesRootDir(filesDir, _countof(filesDir)) ||
                    _snwprintf_s(full, _countof(full), _TRUNCATE,
                                 L"%ls\\%ls", filesDir, name) < 0) {
                    MessageBoxW(hwnd, L"无法定位 files 目录。",
                                L"无法新建文件夹", MB_ICONERROR);
                    return TRUE;
                }

                attr = GetFileAttributesW(full);
                if (attr != INVALID_FILE_ATTRIBUTES) {
                    MessageBoxW(hwnd, L"同名文件或文件夹已存在。",
                                L"无法新建文件夹", MB_ICONWARNING);
                    return TRUE;
                }

                if (!CreateDirectoryW(full, NULL)) {
                    WCHAR err[256];
                    _snwprintf_s(err, _countof(err), _TRUNCATE,
                                 L"创建文件夹失败，错误码：%lu", GetLastError());
                    MessageBoxW(hwnd, err, L"无法新建文件夹", MB_ICONERROR);
                    return TRUE;
                }

                AttachDirFillList(hwnd);
                for (int i = 0; i < g_attachDirListCount; i++) {
                    if (wcscmp(g_attachDirList[i], name) == 0) {
                        SendMessageW(hList, LB_SETCURSEL, (WPARAM)(i + 1), 0);
                        break;
                    }
                }
                SetWindowTextW(hEdit, L"");
                SetFocus(hList);
                return TRUE;
            }
            break;
        }

        case WM_CLOSE:
            g_attachDirChoice[0] = 0;
            g_attachDirConfirmed = FALSE;
            DestroyWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* 弹出目录选择框；返回 TRUE 表示用户确认（relDirOut 为空串表示 files 根）。 */
static BOOL ChooseAttachmentDirModal(HWND parent, WCHAR *relDirOut, size_t relDirCch) {
    static BOOL classRegistered = FALSE;
    int screenWidth, screenHeight, dlgWidth, dlgHeight;
    HWND hDlg;
    BOOL autoSaveWasActive = FALSE;
    MSG msg = {0};
    int getMessageResult;

    if (!classRegistered) {
        WNDCLASSEXW wc = {0};
        wc.cbSize = sizeof(WNDCLASSEXW);
        wc.lpfnWndProc = AttachDirProc;
        wc.hInstance = GetModuleHandle(NULL);
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.lpszClassName = L"SnowLiteAttachDirDlg";
        if (!RegisterClassExW(&wc)) {
            MessageBoxW(parent, L"注册附件目录对话框类失败", L"错误", MB_ICONERROR);
            return FALSE;
        }
        classRegistered = TRUE;
    }

    g_attachDirChoice[0] = 0;
    g_attachDirConfirmed = FALSE;

    screenWidth = GetSystemMetrics(SM_CXSCREEN);
    screenHeight = GetSystemMetrics(SM_CYSCREEN);

    /* 控件按客户区 410 x 336 排布；这里按当前系统的标题栏/边框实际高度反算外框，
       避免"窗口建小了、底部按钮被裁掉"（不同系统与主题的标题栏高度差别很大）。 */
    {
        RECT rc = {0, 0, DPIS(410), DPIS(336)};
        AdjustWindowRectEx(&rc, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE,
                            WS_EX_TOPMOST);
        dlgWidth = rc.right - rc.left;
        dlgHeight = rc.bottom - rc.top;
    }

    hDlg = CreateWindowExW(WS_EX_TOPMOST, L"SnowLiteAttachDirDlg",
                           L"选择附件保存位置",
                           WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                           (screenWidth - dlgWidth) / 2,
                           (screenHeight - dlgHeight) / 2,
                           dlgWidth, dlgHeight,
                           parent, NULL, GetModuleHandle(NULL), NULL);
    if (!hDlg) {
        MessageBoxW(parent, L"创建对话框失败", L"错误", MB_ICONERROR);
        return FALSE;
    }

    EnableWindow(parent, FALSE);

    if (g_hMainWnd) {
        autoSaveWasActive = (KillTimer(g_hMainWnd, IDT_AUTOSAVE) != 0);
    }

    while ((getMessageResult = GetMessageW(&msg, NULL, 0, 0)) > 0) {
        if (!IsWindow(hDlg)) break;
        if (!IsDialogMessageW(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!IsWindow(hDlg)) break;
    }

    if (autoSaveWasActive && g_hMainWnd) {
        SetTimer(g_hMainWnd, IDT_AUTOSAVE, AUTOSAVE_INTERVAL_MS, NULL);
    }
    if (IsWindow(hDlg)) DestroyWindow(hDlg);
    EnableWindow(parent, TRUE);
    SetForegroundWindow(parent);

    if (getMessageResult <= 0) {
        if (getMessageResult == 0) PostQuitMessage((int)msg.wParam);
        return FALSE;
    }

    if (!g_attachDirConfirmed) return FALSE;
    if (relDirOut && relDirCch) {
        wcscpy_s(relDirOut, relDirCch, g_attachDirChoice);
    }
    return TRUE;
}

#define FILE_INSERT_FAILURE_DETAILS_CCH 16384
#define MAX_FILE_INSERT_FAILURE_DETAILS 20

static void RecordFileInsertFailure(WCHAR *details, size_t detailsCount,
                                    int *failureCount, int *shownCount,
                                    const WCHAR *fileName, const WCHAR *reason) {
    WCHAR line[512];
    size_t currentLen;
    size_t lineLen;

    if (!failureCount) return;
    (*failureCount)++;

    if (!details || detailsCount == 0 || !shownCount ||
        *shownCount >= MAX_FILE_INSERT_FAILURE_DETAILS) {
        return;
    }

    _snwprintf_s(line, _countof(line), _TRUNCATE, L"  %s (%s)\r\n",
                 fileName ? fileName : L"(未知文件)",
                 reason ? reason : L"插入失败");
    currentLen = wcslen(details);
    lineLen = wcslen(line);
    if (currentLen + lineLen >= detailsCount) return;

    wcscat_s(details, detailsCount, line);
    (*shownCount)++;
}

/* 记录"落盘名与来源名不同"的情况 —— 名字被改过必须如实告知用户，
   否则用户按原名去找文件会找不到。 */
static void RecordAttachmentRename(WCHAR *details, size_t detailsCount,
                                   int *renameCount, int *shownCount,
                                   const WCHAR *originalName,
                                   const WCHAR *storedName) {
    WCHAR line[700];
    size_t currentLen;
    size_t lineLen;

    if (!renameCount) return;
    (*renameCount)++;

    if (!details || detailsCount == 0 || !shownCount ||
        *shownCount >= MAX_FILE_INSERT_FAILURE_DETAILS) {
        return;
    }

    _snwprintf_s(line, _countof(line), _TRUNCATE, L"  %s\r\n    → %s\r\n",
                 originalName ? originalName : L"(未知文件)",
                 storedName ? storedName : L"(空)");
    currentLen = wcslen(details);
    lineLen = wcslen(line);
    if (currentLen + lineLen >= detailsCount) return;

    wcscat_s(details, detailsCount, line);
    (*shownCount)++;
}

/* 记录本批已复制进 files/ 的目标路径。
   若最终一个链接都没能插进文档（RTF 根组收尾失败），这些文件在库里没有任何引用，
   留在磁盘上就是永远清不掉的孤儿 —— 必须能逐个删掉。 */
static BOOL TrackCopiedPath(WCHAR ***paths, size_t *count, size_t *cap,
                            const WCHAR *destPath) {
    if (!paths || !count || !cap || !destPath || !*destPath) return FALSE;
    if (*count >= *cap) {
        size_t newCap = *cap ? (*cap * 2) : 8;
        WCHAR **grown = (WCHAR**)realloc(*paths, newCap * sizeof(WCHAR*));
        if (!grown) return FALSE;
        *paths = grown;
        *cap = newCap;
    }
    size_t cch = wcslen(destPath) + 1;
    WCHAR *copy = (WCHAR*)malloc(cch * sizeof(WCHAR));
    if (!copy) return FALSE;
    memcpy(copy, destPath, cch * sizeof(WCHAR));
    (*paths)[(*count)++] = copy;
    return TRUE;
}

static void FreeTrackedPaths(WCHAR **paths, size_t count) {
    if (!paths) return;
    for (size_t i = 0; i < count; i++) free(paths[i]);
    free(paths);
}

static void DeleteTrackedPaths(WCHAR **paths, size_t count) {
    if (!paths) return;
    for (size_t i = 0; i < count; i++) {
        if (paths[i]) DeleteFileW(paths[i]);
    }
}

int ProcessFileInsert(const WCHAR *filePaths, const WCHAR *relDir) {
    if (!filePaths || !*filePaths || !g_hEdit) return 0;
    if (!CanInsertFileIntoCurrentNote(TRUE)) return 0;

    WCHAR exePath[MAX_PATH];
    if (!GetExeDir(exePath, _countof(exePath))) return 0;

    WCHAR filesDir[MAX_PATH * 2];
    swprintf_s(filesDir, _countof(filesDir), L"%s\\files", exePath);
    CreateDirectoryW(filesDir, NULL);

    /* 目标目录：files 根，或它下面的一层子目录。必须是已存在的真实目录且不是
       reparse 点 —— 插入时绝不悄悄建目录，也绝不跟随 junction。 */
    WCHAR targetDir[MAX_PATH * 3];
    if (relDir && *relDir) {
        DWORD dirAttr;
        if (!IsValidAttachmentSubDir(relDir)) {
            MessageBoxW(g_hMainWnd, L"目标文件夹名不合法，已取消插入。",
                        L"无法插入", MB_ICONWARNING);
            return 0;
        }
        if (_snwprintf_s(targetDir, _countof(targetDir), _TRUNCATE,
                         L"%ls\\%ls", filesDir, relDir) < 0) {
            MessageBoxW(g_hMainWnd, L"目标文件夹路径过长，已取消插入。",
                        L"无法插入", MB_ICONWARNING);
            return 0;
        }
        dirAttr = GetFileAttributesW(targetDir);
        if (dirAttr == INVALID_FILE_ATTRIBUTES ||
            !(dirAttr & FILE_ATTRIBUTE_DIRECTORY) ||
            (dirAttr & FILE_ATTRIBUTE_REPARSE_POINT)) {
            MessageBoxW(g_hMainWnd,
                        L"目标文件夹不存在或不是普通文件夹，已取消插入。\n"
                        L"请重新选择附件保存位置。",
                        L"无法插入", MB_ICONWARNING);
            return 0;
        }
    } else {
        wcscpy_s(targetDir, _countof(targetDir), filesDir);
    }

    /* 附件链接以 RTF 域形式插入（蓝色下划线，单击打开），缓存为动态 RTF 文档 */
    char *rtfLinks = NULL;
    size_t rtfCap = 0, rtfLen = 0;

    /* 本批已成功复制到 files/ 的目标路径，用于"一个都没插进去"时清理孤儿文件 */
    WCHAR **copiedPaths = NULL;
    size_t copiedCount = 0, copiedCap = 0;

    int copySuccessCount = 0;
    int failureCount = 0;
    int shownFailureCount = 0;
    WCHAR failureDetails[FILE_INSERT_FAILURE_DETAILS_CCH] = {0};

    int renameCount = 0;
    int shownRenameCount = 0;
    WCHAR renameDetails[FILE_INSERT_FAILURE_DETAILS_CCH] = {0};
    
    const WCHAR *srcPath = filePaths;
    while (*srcPath) {
        const WCHAR *fileName = wcsrchr(srcPath, L'\\');
        const WCHAR *slashName = wcsrchr(srcPath, L'/');
        if (!fileName || (slashName && slashName > fileName)) fileName = slashName;
        fileName = fileName ? fileName + 1 : srcPath;

        /* 文件名先过"预算 + 清洗"：超长就截短（保留扩展名），非法字符换成下划线，
           绝不因为名字长或带怪字符就整个文件插不进去。 */
        WCHAR safeName[ATTACH_NAME_MAX_LEN + 8];
        BOOL renamed = FALSE;
        int nameBudget = AttachmentNameBudget(exePath, relDir);
        if (nameBudget < 8) {
            RecordFileInsertFailure(
                failureDetails, _countof(failureDetails),
                &failureCount, &shownFailureCount,
                fileName, L"程序目录或目标文件夹路径过长，放不下附件");
            srcPath += wcslen(srcPath) + 1;
            continue;
        }
        if (!SanitizeAttachmentFileName(fileName, nameBudget,
                                        safeName, _countof(safeName), &renamed)) {
            RecordFileInsertFailure(
                failureDetails, _countof(failureDetails),
                &failureCount, &shownFailureCount,
                fileName, L"文件名没有可用字符（只有空格、点或控制字符）");
            srcPath += wcslen(srcPath) + 1;
            continue;
        }

        WIN32_FILE_ATTRIBUTE_DATA fileAttr;
        if (!GetFileAttributesExW(srcPath, GetFileExInfoStandard, &fileAttr) ||
            (fileAttr.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            RecordFileInsertFailure(
                failureDetails, _countof(failureDetails),
                &failureCount, &shownFailureCount,
                fileName, L"文件不存在、不可读或不是普通文件");
            srcPath += wcslen(srcPath) + 1;
            continue;
        }

        ULONGLONG fileSize =
            ((ULONGLONG)fileAttr.nFileSizeHigh << 32) | fileAttr.nFileSizeLow;
        if (fileSize > MAX_ATTACHMENT_FILE_BYTES) {
            WCHAR reason[128];
            _snwprintf_s(reason, _countof(reason), _TRUNCATE,
                         L"跳过：超过 %lluMB 大小限制",
                         (unsigned long long)MAX_ATTACHMENT_FILE_MB);
            RecordFileInsertFailure(
                failureDetails, _countof(failureDetails),
                &failureCount, &shownFailureCount,
                fileName, reason);
            srcPath += wcslen(srcPath) + 1;
            continue;
        }
       
        WCHAR storedName[MAX_PATH * 2];
        WCHAR destPath[MAX_PATH * 3];
        if (!BuildUniqueAttachmentPath(
                targetDir, safeName, IsDangerousExtension(safeName),
                storedName, _countof(storedName),
                destPath, _countof(destPath))) {
            RecordFileInsertFailure(
                failureDetails, _countof(failureDetails),
                &failureCount, &shownFailureCount,
                fileName, L"无法生成唯一文件名");
            srcPath += wcslen(srcPath) + 1;
            continue;
        }
        
        if (CopyFileW(srcPath, destPath, TRUE)) {
            if (!TrackCopiedPath(&copiedPaths, &copiedCount, &copiedCap, destPath)) {
                DeleteFileW(destPath);
                RecordFileInsertFailure(
                    failureDetails, _countof(failureDetails),
                    &failureCount, &shownFailureCount,
                    fileName, L"内存不足，无法记录已复制的文件");
                srcPath += wcslen(srcPath) + 1;
                continue;
            }
            WCHAR relPath[ATTACH_REL_MAX_CCH];
            if (relDir && *relDir) {
                _snwprintf_s(relPath, _countof(relPath), _TRUNCATE,
                             L"%ls/%ls", relDir, storedName);
            } else {
                wcscpy_s(relPath, _countof(relPath), storedName);
            }
            if (!IsValidAttachmentRelPath(relPath) ||
                !AppendAttachmentLinkRtf(&rtfLinks, &rtfCap, &rtfLen,
                                         relPath, storedName)) {
                /* 链接没进 RTF → 该文件在库里无引用，立刻删除（跟踪表里的重复删除无副作用） */
                DeleteFileW(destPath);
                RecordFileInsertFailure(
                    failureDetails, _countof(failureDetails),
                    &failureCount, &shownFailureCount,
                    fileName, L"无法写入附件链接（路径或缓冲区异常）");
                srcPath += wcslen(srcPath) + 1;
                continue;
            }
            copySuccessCount++;
            if (renamed) {
                RecordAttachmentRename(renameDetails, _countof(renameDetails),
                                       &renameCount, &shownRenameCount,
                                       fileName, storedName);
            }
        } else {
            WCHAR reason[128];
            _snwprintf_s(reason, _countof(reason), _TRUNCATE,
                         L"复制失败，错误码:%lu", GetLastError());
            RecordFileInsertFailure(
                failureDetails, _countof(failureDetails),
                &failureCount, &shownFailureCount,
                fileName, reason);
        }

        srcPath += wcslen(srcPath) + 1;
    }

    if (rtfLinks && rtfLen > 0) {
        // 插入位置的唯一定义：当前光标位置。
        // 菜单插入：光标就是用户在编辑器中的插入点；
        // 拖入文件：WM_DROPFILES 已先用 EM_EXSETSEL 把光标移到释放点。
        // 全程只使用 RichEdit 自身的消息体系（EXGETSEL/EXSETSEL/EM_STREAMIN），
        // 不做任何与长度 API 的跨体系比较，位置行为完全确定。
        int selStart, selEnd;
        GetSelectionRich(g_hEdit, &selStart, &selEnd);

        /* 光标前若是本行的缩进空白：插入点回退到行首，保证第一条与后续条目对齐；
           并把这段空白一并选进替换范围 —— 只回退不替换的话，它会被挤到最后一条
           链接后面，变成一行什么都没有的垃圾。 */
        {
            int lineStart = -1;
            int snapped = SnapInsertPosToLineStart(g_hEdit, selStart, &lineStart);
            CHARRANGE cr;
            if (lineStart >= 0 && lineStart < selStart) {
                cr.cpMin = lineStart;
                cr.cpMax = selStart;
            } else {
                cr.cpMin = snapped;
                cr.cpMax = snapped;
            }
            SendMessage(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&cr);
        }

        if (!AppendRtfLit(rtfLinks, rtfCap, &rtfLen, "}")) {
            /* 根组收尾放不下：整段 RTF 不完整，插入会破坏文档结构。
               这次一个链接都没进文档 → 本批已复制的文件全部无引用，删掉不留孤儿。 */
            UpdateStatusBar(L"插入文件失败：缓冲区不足");
            DeleteTrackedPaths(copiedPaths, copiedCount);
            /* 不要把 copiedCount 清零：后面 FreeTrackedPaths 要靠它释放每个路径字符串
               （清零会让这些堆字符串全部泄漏）。DeleteTrackedPaths 只删文件，不释放内存。 */
            copySuccessCount = 0;
        } else {
            SendMessageW(g_hEdit, EM_HIDESELECTION, FALSE, 0);
            RtfInBuffer in = {0};
            in.data = rtfLinks;
            in.len = rtfLen;
            in.pos = 0;
            EDITSTREAM es = {0};
            es.dwCookie = (DWORD_PTR)&in;
            es.pfnCallback = EditStreamInCallback;
            SendMessageW(g_hEdit, EM_STREAMIN, SF_RTF | SFF_SELECTION, (LPARAM)&es);

            if (es.dwError != 0 || in.pos != in.len) {
                /* 流输入失败：正文可能只写进了一部分，绝不能再宣称成功并置脏。
                   已插入的半截链接仍指向真实文件，故此处不删文件（宁可留孤儿，
                   也不能让文档里的链接指向不存在的文件）。 */
                UpdateStatusBar(L"插入文件失败：无法写入编辑区，请检查文档是否已损坏");
                copySuccessCount = 0;
            } else {
                // 插入后把光标滚动到可见，用户立即看到文件链接插入的位置
                SendMessage(g_hEdit, EM_SCROLLCARET, 0, 0);

                g_noteDirty = TRUE;
                UpdateSaveStateStatus();
            }
        }
    }

    FreeTrackedPaths(copiedPaths, copiedCount);
    copiedPaths = NULL;
    copiedCount = 0;
    copiedCap = 0;

    if (failureCount > 0) {
        if (failureCount > shownFailureCount) {
            WCHAR omitted[128];
            _snwprintf_s(omitted, _countof(omitted), _TRUNCATE,
                         L"  ...另有 %d 个失败项未显示\r\n",
                         failureCount - shownFailureCount);
            if (wcslen(failureDetails) + wcslen(omitted) <
                _countof(failureDetails)) {
                wcscat_s(failureDetails, _countof(failureDetails), omitted);
            }
        }

        if (renameCount > 0) {
            WCHAR head[160];
            _snwprintf_s(head, _countof(head), _TRUNCATE,
                         L"\r\n以下 %d 个文件名过长或含非法字符，已自动调整后保存：\r\n",
                         renameCount);
            if (wcslen(failureDetails) + wcslen(head) + wcslen(renameDetails) + 2 <
                _countof(failureDetails)) {
                wcscat_s(failureDetails, _countof(failureDetails), head);
                wcscat_s(failureDetails, _countof(failureDetails), renameDetails);
            }
        }

        WCHAR title[128];
        _snwprintf_s(title, _countof(title), _TRUNCATE,
                     L"%d 个文件未插入", failureCount);
        MessageBoxW(g_hMainWnd,
                    failureDetails[0] ? failureDetails : L"部分文件未能插入。",
                    title, MB_OK | MB_ICONWARNING);
    } else if (renameCount > 0) {
        WCHAR msg[FILE_INSERT_FAILURE_DETAILS_CCH];
        _snwprintf_s(msg, _countof(msg), _TRUNCATE,
                     L"以下 %d 个文件名过长或含非法字符，已自动调整后保存：\r\n\r\n%ls",
                     renameCount, renameDetails);
        MessageBoxW(g_hMainWnd, msg, L"文件名已自动调整",
                    MB_OK | MB_ICONINFORMATION);
    }

    free(rtfLinks);
    SetFocus(g_hEdit);

    return copySuccessCount;
}

// ==================== OLE 拖放接管：文件拖入的“光标引导 + 释放点插入” ====================
// Win10 的 msftedit 内置合成拖放光标（不依赖窗口焦点），拖动经过时自带引导；
// Win7 的 RichEdit 4.1 没有该机制，且系统光标在拖放期间因焦点在源窗口而被隐藏，
// 看不到插入位置引导。这里接管 RichEdit 的 IDropTarget：
//   - 文件拖动（CF_HDROP）：拖动期间取回焦点并移动光标到鼠标下方（可见引导），
//     释放时光标已在释放点，直接在当前光标插入（复用 ProcessFileInsert）。
//   - 其他格式（如编辑区内文本拖放）：委托 RichEdit 原生 drop target，行为不变。

typedef struct FileDropTarget {
    IDropTargetVtbl *lpVtbl;
    LONG ref;
    HWND hEdit;
    IDropTarget *pNative;   // RichEdit 原生 drop target（可能为 NULL）
    BOOL fileDrag;          // 当前拖动携带文件
    BOOL nativeActive;      // 原生 target 已 DragEnter
    CHARRANGE savedSel;     // 拖动开始前的选区（取消拖动时恢复）
} FileDropTarget;

static FileDropTarget g_fileDropTarget;

static BOOL FileDropDataHasFiles(IDataObject *pData) {
    FORMATETC fmt = {CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    return pData && pData->lpVtbl->QueryGetData(pData, &fmt) == S_OK;
}

static void FileDropMoveCaret(FileDropTarget *self, POINTL ptl) {
    POINT pt;
    pt.x = (LONG)ptl.x;
    pt.y = (LONG)ptl.y;
    ScreenToClient(self->hEdit, &pt);
    RECT rc;
    GetClientRect(self->hEdit, &rc);
    const int PAD_X = 4;
    const int PAD_Y = 2;
    if (pt.x < PAD_X) pt.x = PAD_X;
    if (pt.y < PAD_Y) pt.y = PAD_Y;
    if (pt.x >= rc.right - PAD_X)  pt.x = rc.right - PAD_X - 1;
    if (pt.y >= rc.bottom - PAD_Y) pt.y = rc.bottom - PAD_Y - 1;
    LRESULT res = SendMessage(self->hEdit, EM_CHARFROMPOS, 0, (LPARAM)&pt);
    int cp = (int)res;
    if (cp >= 0) {
        CHARRANGE cr = {cp, cp};
        SendMessage(self->hEdit, EM_EXSETSEL, 0, (LPARAM)&cr);
    }
}

static HRESULT STDMETHODCALLTYPE FileDrop_QueryInterface(IDropTarget *pThis, REFIID riid, void **ppv) {
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDropTarget)) {
        *ppv = pThis;
        pThis->lpVtbl->AddRef(pThis);
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE FileDrop_AddRef(IDropTarget *pThis) {
    FileDropTarget *self = (FileDropTarget *)pThis;
    return (ULONG)InterlockedIncrement(&self->ref);
}

static ULONG STDMETHODCALLTYPE FileDrop_Release(IDropTarget *pThis) {
    FileDropTarget *self = (FileDropTarget *)pThis;
    return (ULONG)InterlockedDecrement(&self->ref);
}

static HRESULT STDMETHODCALLTYPE FileDrop_DragEnter(IDropTarget *pThis, IDataObject *pData,
        DWORD grfKeyState, POINTL ptl, DWORD *pdwEffect) {
    FileDropTarget *self = (FileDropTarget *)pThis;
    (void)grfKeyState;

    self->fileDrag = FileDropDataHasFiles(pData);

    if (self->fileDrag) {
        // 拖放期间焦点在源窗口（资源管理器），系统光标因此被隐藏（Win7 尤其明显）。
        // 取回焦点让 RichEdit 显示光标，随后移动光标形成可见的插入位置引导。
        SetFocus(self->hEdit);
        CHARRANGE cur = {-1, -1};
        SendMessage(self->hEdit, EM_EXGETSEL, 0, (LPARAM)&cur);
        self->savedSel = cur;
        FileDropMoveCaret(self, ptl);
        *pdwEffect = DROPEFFECT_COPY;
        return S_OK;
    }

    if (self->pNative) {
        self->nativeActive = TRUE;
        return self->pNative->lpVtbl->DragEnter(self->pNative, pData, grfKeyState, ptl, pdwEffect);
    }
    *pdwEffect = DROPEFFECT_NONE;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE FileDrop_DragOver(IDropTarget *pThis,
        DWORD grfKeyState, POINTL ptl, DWORD *pdwEffect) {
    FileDropTarget *self = (FileDropTarget *)pThis;
    (void)grfKeyState;

    if (self->fileDrag) {
        FileDropMoveCaret(self, ptl);
        *pdwEffect = DROPEFFECT_COPY;
        return S_OK;
    }
    if (self->nativeActive && self->pNative) {
        return self->pNative->lpVtbl->DragOver(self->pNative, grfKeyState, ptl, pdwEffect);
    }
    *pdwEffect = DROPEFFECT_NONE;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE FileDrop_DragLeave(IDropTarget *pThis) {
    FileDropTarget *self = (FileDropTarget *)pThis;

    if (self->fileDrag) {
        self->fileDrag = FALSE;
        // 取消拖动：恢复拖动前的选区/光标
        SendMessage(self->hEdit, EM_EXSETSEL, 0, (LPARAM)&self->savedSel);
        return S_OK;
    }
    if (self->nativeActive && self->pNative) {
        self->nativeActive = FALSE;
        return self->pNative->lpVtbl->DragLeave(self->pNative);
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE FileDrop_Drop(IDropTarget *pThis, IDataObject *pData,
        DWORD grfKeyState, POINTL ptl, DWORD *pdwEffect) {
    FileDropTarget *self = (FileDropTarget *)pThis;
    (void)grfKeyState;

    if (self->fileDrag && FileDropDataHasFiles(pData)) {
        self->fileDrag = FALSE;
        *pdwEffect = DROPEFFECT_COPY;

        // 光标精确停在释放点，ProcessFileInsert 在“当前光标”处插入
        FileDropMoveCaret(self, ptl);

        FORMATETC fmt = {CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM stg = {0};
        if (SUCCEEDED(pData->lpVtbl->GetData(pData, &fmt, &stg)) && stg.hGlobal) {
            HDROP hDrop = (HDROP)stg.hGlobal;
            UINT fileCount = DragQueryFileW(hDrop, 0xFFFFFFFF, NULL, 0);
            size_t totalChars = 1;
            for (UINT i = 0; i < fileCount; i++) {
                totalChars += (size_t)DragQueryFileW(hDrop, i, NULL, 0) + 1;
            }
            WCHAR *fileNames = (WCHAR *)calloc(totalChars, sizeof(WCHAR));
            if (fileNames) {
                WCHAR *p = fileNames;
                for (UINT i = 0; i < fileCount; i++) {
                    UINT len = DragQueryFileW(hDrop, i, NULL, 0);
                    if (len > 0 &&
                        DragQueryFileW(hDrop, i, p, len + 1) == len) {
                        p += len + 1;
                    }
                }
                *p = 0;

                /* 不在 OLE 回调里弹模态框：把文件列表与插入点交给主窗口异步处理，
                   避免拖放会话尚未结束时重入 DropTarget。 */
                AttachDropRequest *req =
                    (AttachDropRequest*)calloc(1, sizeof(AttachDropRequest));
                if (req) {
                    CHARRANGE cr = {-1, -1};
                    SendMessage(self->hEdit, EM_EXGETSEL, 0, (LPARAM)&cr);
                    req->files = fileNames;
                    req->cp = (cr.cpMin >= 0) ? cr.cpMin : -1;
                    if (g_hMainWnd &&
                        PostMessageW(g_hMainWnd, WM_ATTACH_DROP_PICK, 0,
                                     (LPARAM)req)) {
                        fileNames = NULL;   /* 所有权交给主窗口 */
                    } else {
                        free(req);
                    }
                }
                free(fileNames);
            }
            ReleaseStgMedium(&stg);
        }
        return S_OK;
    }

    self->fileDrag = FALSE;
    if (self->nativeActive && self->pNative) {
        self->nativeActive = FALSE;
        return self->pNative->lpVtbl->Drop(self->pNative, pData, grfKeyState, ptl, pdwEffect);
    }
    *pdwEffect = DROPEFFECT_NONE;
    return S_OK;
}

static IDropTargetVtbl g_fileDropVtbl = {
    FileDrop_QueryInterface,
    FileDrop_AddRef,
    FileDrop_Release,
    FileDrop_DragEnter,
    FileDrop_DragOver,
    FileDrop_DragLeave,
    FileDrop_Drop
};

static void InstallFileDropTarget(HWND hEdit) {
    // OLE32 以窗口属性保存已注册的 drop target；取出保留用于非文件拖放委托
    IDropTarget *pNative = (IDropTarget *)GetPropW(hEdit, L"OleDropTargetInterface");
    if (!pNative) pNative = (IDropTarget *)GetPropA(hEdit, "OleDropTargetInterface");
    if (pNative) pNative->lpVtbl->AddRef(pNative);

    RevokeDragDrop(hEdit);

    ZeroMemory(&g_fileDropTarget, sizeof(g_fileDropTarget));
    g_fileDropTarget.lpVtbl = &g_fileDropVtbl;
    g_fileDropTarget.ref = 1;
    g_fileDropTarget.hEdit = hEdit;
    g_fileDropTarget.pNative = pNative;

    if (FAILED(RegisterDragDrop(hEdit, (IDropTarget *)&g_fileDropTarget)) && pNative) {
        // 接管失败则还原原生行为
        RegisterDragDrop(hEdit, pNative);
        pNative->lpVtbl->Release(pNative);
        g_fileDropTarget.pNative = NULL;
    }
}

static WCHAR* ExpandFileDialogSelection(const WCHAR *selection) {
    if (!selection || !*selection) return NULL;

    size_t directoryLen = wcslen(selection);
    const WCHAR *firstName = selection + directoryLen + 1;
    if (!*firstName) {
        WCHAR *singlePath =
            (WCHAR*)calloc(directoryLen + 2, sizeof(WCHAR));
        if (!singlePath) return NULL;
        memcpy(singlePath, selection, (directoryLen + 1) * sizeof(WCHAR));
        return singlePath;
    }

    BOOL needsSlash = directoryLen > 0 &&
                      selection[directoryLen - 1] != L'\\' &&
                      selection[directoryLen - 1] != L'/';
    size_t totalChars = 1;
    for (const WCHAR *name = firstName; *name; name += wcslen(name) + 1) {
        size_t nameLen = wcslen(name);
        if (directoryLen > SIZE_MAX - nameLen - (needsSlash ? 2 : 1) ||
            totalChars > SIZE_MAX - directoryLen - nameLen -
                         (needsSlash ? 2 : 1)) {
            return NULL;
        }
        totalChars += directoryLen + nameLen + (needsSlash ? 2 : 1);
    }

    WCHAR *fullPaths = (WCHAR*)calloc(totalChars, sizeof(WCHAR));
    if (!fullPaths) return NULL;

    WCHAR *out = fullPaths;
    for (const WCHAR *name = firstName; *name; name += wcslen(name) + 1) {
        size_t nameLen = wcslen(name);
        memcpy(out, selection, directoryLen * sizeof(WCHAR));
        out += directoryLen;
        if (needsSlash) *out++ = L'\\';
        memcpy(out, name, (nameLen + 1) * sizeof(WCHAR));
        out += nameLen + 1;
    }
    *out = 0;
    return fullPaths;
}

void InsertFile(void) {
    #define MAX_SELECT_FILES_INSERT 262144
    WCHAR *fileNames =
        (WCHAR*)calloc(MAX_SELECT_FILES_INSERT, sizeof(WCHAR));
    if (!fileNames) {
        MessageBoxW(g_hMainWnd, L"内存不足，无法选择文件", L"错误", MB_ICONERROR);
        return;
    }
    fileNames[0] = 0;

    OPENFILENAMEW ofn = {0};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hMainWnd;
    ofn.lpstrFilter = L"所有文件\0*.*\0";
    ofn.lpstrFile = fileNames;
    ofn.nMaxFile = MAX_SELECT_FILES_INSERT;
    ofn.lpstrTitle = L"选择要插入的文件";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_ALLOWMULTISELECT | OFN_EXPLORER;
    
    if (!GetOpenFileNameW(&ofn)) {
        free(fileNames);
        return;
    }

    WCHAR *fullPaths = ExpandFileDialogSelection(fileNames);
    free(fileNames);
    if (!fullPaths) {
        MessageBoxW(g_hMainWnd, L"无法处理所选文件路径。",
                    L"错误", MB_ICONERROR);
        return;
    }

    WCHAR relDir[ATTACH_REL_MAX_CCH];
    if (!ChooseAttachmentDirModal(g_hMainWnd, relDir, _countof(relDir))) {
        free(fullPaths);
        return;
    }

    int successCount = ProcessFileInsert(fullPaths, relDir);
    free(fullPaths);
    
    WCHAR msg[256];
    if (successCount > 0) {
        _snwprintf_s(msg, _countof(msg), _TRUNCATE,
                     L"成功复制 %d 个文件到 files%ls%ls", successCount,
                     relDir[0] ? L"\\" : L"", relDir);
    } else {
        wcscpy(msg, L"文件复制失败，请检查文件是否可读");
    }
    UpdateStatusBar(msg);
}

// ==================== 查找 RTF 控制字（跳过转义） ====================
static const char* FindCtrlWord(const char* p, const char* kw) {
    if (!p || !kw) return NULL;
    size_t klen = strlen(kw);
    for (; *p; p++) {
        if (*p == '\\' && (p[1] == '\\' || p[1] == '{' || p[1] == '}')) { p++; continue; }
        if (*p == '\\' && strncmp(p, kw, klen) == 0) return p;
    }
    return NULL;
}

/* ---- 右键菜单转发状态（装 OLE 回调后 RichEdit 不再发 WM_CONTEXTMENU）---- */
DWORD g_lastCtxMenuTick = 0;    // 上次处理 WM_CONTEXTMENU 的时间戳（防菜单弹两次）
BOOL  g_ctxMenuOpening = FALSE; // 右键菜单弹出中的递归锁

// =====================================================================
// Win7 / Vista (RichEdit 4.1) 图片兼容层
// ---------------------------------------------------------------------
// 依据 MSDN「RichEdit 8.0 Image Support」(Murray Sargent, RichEdit 架构师)：
//   "Up until RichEdit 8.0, RichEdit's native image support was limited to
//    metafiles, enhanced metafiles, and simple images like bitmaps (bmp's).
//    ... RichEdit 8.0 uses this component [WIC] to provide image support
//    for jpg's png's and gif's."
// 即 Win7 的 msftedit.dll（RichEdit 4.1）**不能解码 \pngblip / \jpegblip**，
// 只有 Win8+ 的 RichEdit 8.x 才行。
//
// 实测还发现第二个必要条件（两代 RichEdit 都验证过）：
//   **RichEdit 必须通过 EM_SETOLECALLBACK 装上 IRichEditOleCallback，
//     才会真正持有 \wmetafile8 图片对象；没装时会把图片静默丢弃。**
//   （\pngblip 走 WIC 路径不受影响，所以 Win10 上一直看不出问题。）
//
// 于是 Win7 上的两个后果：
//   1) 打开含 PNG 图片的笔记 —— 编辑区一片空白，图片不显示；
//   2) 编辑后保存 —— RichEdit 内部压根没有这个图片对象，EM_STREAMOUT 流出
//      的 RTF 里图片被静默丢弃，**图片永久丢失**（比不显示更严重）。
//
// 对策：磁盘上始终保留紧凑的 \pngblip / \jpegblip（跨平台、体积小）；
//   · 载入 / 粘贴：PNG/JPEG -> WMF(\wmetafile8)，让 4.1 能画出来；
//   · 保存       ：WMF -> PNG，避免 WMF 内未压缩位图导致体积暴涨
//                  （实测 12.4 倍）以及触发图片体积上限而无法保存。
// 仅在「RichEdit 不认 PNG」时启用；Win8/10 的 RichEdit 8.x 全程走原路径，
// 零开销、零行为变化。
//
// 关于图片格式（由 RichEdit 自己粘贴位图后流出 RTF 实测得到）：
//   \wmetafile8 里装的是 **WMF 字节**（METAHEADER 01 00 09 00 00 03 开头，
//   内含 META_STRETCHDIB 0x0F43 记录），不是 EMF；用 EMF 字节会被丢弃。
// =====================================================================

// RichEdit 主版本号缓存：-1 未探测；0 探测失败；>=8 支持 PNG/JPEG blip
int g_richEditMajorVersion = -1;

#define COMPAT_IMG_MAX_DIM      8192                        // 单边最大像素
// 单个图元文件（WMF）上限。WMF 里的 STRETCHDIB 记录带一份未压缩位图，
// 体积约 = 宽x高x3，所以这里放得比较宽，真正的守门人是单边像素上限。
#define COMPAT_META_MAX_BYTES   (64u * 1024u * 1024u)
#define COMPAT_WMV_MAX_BYTES    (256u * 1024u * 1024u)      // 解码像素缓冲上限

/* ---------- 可增长字符串/字节缓冲 ---------- */
typedef struct {
    char  *buf;
    size_t len;
    size_t cap;
} CompatBuf;

static BOOL CompatBufReserve(CompatBuf *b, size_t extra) {
    if (b->len + extra + 1 <= b->cap) return TRUE;
    size_t want = b->cap ? b->cap : 1024;
    while (want < b->len + extra + 1) {
        if (want > (SIZE_MAX / 2)) { want = b->len + extra + 1; break; }
        want *= 2;
    }
    char *nb = (char*)realloc(b->buf, want);
    if (!nb) return FALSE;
    b->buf = nb;
    b->cap = want;
    return TRUE;
}

static BOOL CompatBufAppend(CompatBuf *b, const char *p, size_t n) {
    if (n == 0) return TRUE;
    if (!p) return FALSE;
    if (!CompatBufReserve(b, n)) return FALSE;
    memcpy(b->buf + b->len, p, n);
    b->len += n;
    b->buf[b->len] = 0;
    return TRUE;
}

static BOOL CompatBufPuts(CompatBuf *b, const char *s) {
    return CompatBufAppend(b, s, s ? strlen(s) : 0);
}

static void CompatBufFree(CompatBuf *b) {
    free(b->buf);
    b->buf = NULL;
    b->len = 0;
    b->cap = 0;
}

/* 追加十六进制文本（小写，与 RichEdit/Word 一致） */
static BOOL CompatBufAppendHex(CompatBuf *b, const BYTE *data, size_t len) {
    static const char HEXDIGITS[] = "0123456789abcdef";
    if (len == 0) return TRUE;
    if (!CompatBufReserve(b, len * 2)) return FALSE;
    for (size_t i = 0; i < len; i++) {
        b->buf[b->len++] = HEXDIGITS[data[i] >> 4];
        b->buf[b->len++] = HEXDIGITS[data[i] & 0x0F];
    }
    b->buf[b->len] = 0;
    return TRUE;
}

static int CompatHexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* ---------- RichEdit 版本探测 ---------- */
static int SnowLiteRichEditMajorVersion(void) {
    if (g_richEditMajorVersion >= 0) return g_richEditMajorVersion;

    int major = 0;
    WCHAR path[MAX_PATH] = {0};
    HMODULE h = GetModuleHandleW(L"msftedit.dll");
    if (!h) h = GetModuleHandleW(L"riched20.dll");
    if (h && GetModuleFileNameW(h, path, _countof(path)) == 0) path[0] = 0;

    if (path[0]) {
        DWORD dummy = 0;
        DWORD size = GetFileVersionInfoSizeW(path, &dummy);
        if (size > 0) {
            void *block = malloc(size);
            if (block) {
                if (GetFileVersionInfoW(path, 0, size, block)) {
                    VS_FIXEDFILEINFO *fi = NULL;
                    UINT fLen = 0;
                    if (VerQueryValueW(block, L"\\", (LPVOID*)&fi, &fLen) &&
                        fi && fLen >= sizeof(VS_FIXEDFILEINFO)) {
                        major = (int)HIWORD(fi->dwFileVersionMS);
                    }
                }
                free(block);
            }
        }
    }

    g_richEditMajorVersion = major > 0 ? major : 0;
    return g_richEditMajorVersion;
}

/* ---------- 可靠的操作系统版本探测 ----------
 * 为什么不用 GetVersion/GetVersionEx：
 *   本程序 manifest 声明了 Common-Controls 6.0 依赖（启用视觉样式），
 *   Windows 会建立 SxS 激活上下文，导致 GetVersion/GetVersionEx 一律
 *   返回 6.2（"版本谎言"），且 **连系统 DLL 的文件版本资源都会被改写**：
 *   实测同一路径 C:\WINDOWS\SYSTEM32\msftedit.dll
 *     · 不带 manifest 的进程读 dwFileVersionMS = 0x000A0000（10.0）
 *     · 带本程序 manifest 的进程读 dwFileVersionMS = 0x00060002（6.0.2）
 *   于是 RichEditNeedsImageCompat() 曾把 Win10/11 误判成"需要 Win7 兼容"，
 *   强制把 PNG 转成 WMF —— 而 Win8+ 的 RichEdit 渲染 \wmetafile8 会失真
 *   （图片只占占位框左上角），这正是用户反馈的图片显示问题根源。
 *
 *   RtlGetVersion 直接问内核，不受 manifest/激活上下文影响，实测在带
 *   manifest 的进程里仍返回真实版本（Win11 = 10.0.26200）。 */
static BOOL SnowLiteIsWin8OrLater(void) {
    typedef LONG (WINAPI *FN_RtlGetVersion)(PRTL_OSVERSIONINFOW);
    static int cached = -1;
    if (cached >= 0) return cached;

    BOOL win8plus = FALSE;
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    FN_RtlGetVersion rgv = nt
        ? (FN_RtlGetVersion)(void*)GetProcAddress(nt, "RtlGetVersion")
        : NULL;
    RTL_OSVERSIONINFOW vi;
    ZeroMemory(&vi, sizeof(vi));
    vi.dwOSVersionInfoSize = sizeof(vi);
    if (rgv && rgv(&vi) == 0) {
        win8plus = (vi.dwMajorVersion > 6) ||
                   (vi.dwMajorVersion == 6 && vi.dwMinorVersion >= 2);
    } else {
        /* 极少数情况拿不到内核版本：退到 GetVersionEx 的诚实子集。
           注意此处**不能**用 GetVersion()，它受 manifest 影响。 */
        win8plus = FALSE;
    }
    cached = win8plus ? 1 : 0;
    return win8plus;
}

// 该 RichEdit 是否缺少 PNG/JPEG 解码能力（需要走兼容转换）
// 判定原则：以**操作系统**为准，而不是以（会被 manifest 改写而不可靠的）
// DLL 文件版本号为准。Win8+ 自带的 RichEdit 一定支持 PNG/JPEG；
// 只有 Win7 及更早（6.1-）才需要转 WMF。
static BOOL RichEditNeedsImageCompat(void) {
    if (SnowLiteIsWin8OrLater()) return FALSE;   // Win8/8.1/10/11：原生 PNG 路径

    // 到这里系统仍是 Win7 或更早（真正的旧系统）：再校验一下 dll 版本，
    // 若版本号读得到且 ≥8（例如用户手动替换过 msftedit.dll），也按原生走。
    int v = SnowLiteRichEditMajorVersion();
    if (v >= 8) return FALSE;
    return TRUE;
}

/* ---------- 建立 WIC 工厂（每次调用独立，用完即释放） ---------- */
static IWICImagingFactory* CompatCreateWicFactory(void) {
    IWICImagingFactory *factory = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL,
                                  CLSCTX_INPROC_SERVER,
                                  &IID_IWICImagingFactory, (void**)&factory);
    if (FAILED(hr)) return NULL;
    return factory;
}

/* ---------- 把 alpha 一律置为不透明 ----------
   ⚠ 关键坑：GDI 往 32bpp BI_RGB 的 DIBSection 里画东西时**不写第 4 字节**，
   新建的 DIB 该字节是 0。所以图元文件渲染完必须先强行置 alpha=255，
   否则后面按「alpha=0 即透明」合成白底，会把整幅图洗成全白。 */
static void CompatForceOpaque(BYTE *bgra, UINT w, UINT h) {
    size_t total = (size_t)w * h;
    for (size_t i = 0; i < total; i++) bgra[i * 4 + 3] = 255;
}

/* ---------- 透明像素合成到白底（RichEdit 位图不支持 alpha） ---------- */
static void CompatCompositeOnWhite(BYTE *bgra, UINT w, UINT h) {
    size_t total = (size_t)w * h;
    for (size_t i = 0; i < total; i++) {
        BYTE *px = bgra + i * 4;
        UINT a = px[3];
        if (a == 255) continue;
        px[0] = (BYTE)(((UINT)px[0] * a + 255u * (255u - a) + 127u) / 255u);
        px[1] = (BYTE)(((UINT)px[1] * a + 255u * (255u - a) + 127u) / 255u);
        px[2] = (BYTE)(((UINT)px[2] * a + 255u * (255u - a) + 127u) / 255u);
        px[3] = 255;
    }
}

/* ---------- 用 WIC 把内存中的 PNG/JPEG/GIF 解成 32bpp BGRA ---------- */
static BYTE* CompatDecodeImageToBgra(const BYTE *data, size_t len,
                                     UINT *outW, UINT *outH) {
    if (!data || len == 0 || len > 0x7FFFFFFFu) return NULL;

    IWICImagingFactory   *factory = CompatCreateWicFactory();
    if (!factory) return NULL;

    IWICStream           *stream  = NULL;
    IWICBitmapDecoder    *decoder = NULL;
    IWICBitmapFrameDecode *frame  = NULL;
    IWICFormatConverter  *conv    = NULL;
    BYTE *pixels = NULL;
    UINT w = 0, h = 0;

    do {
        if (FAILED(factory->lpVtbl->CreateStream(factory, &stream)) || !stream) break;
        // InitializeFromMemory 只是读取，不会改动缓冲内容
        if (FAILED(stream->lpVtbl->InitializeFromMemory(stream,
                (BYTE*)data, (DWORD)len))) break;
        if (FAILED(factory->lpVtbl->CreateDecoderFromStream(factory,
                (IStream*)stream, NULL, WICDecodeMetadataCacheOnDemand,
                &decoder)) || !decoder) break;
        if (FAILED(decoder->lpVtbl->GetFrame(decoder, 0, &frame)) || !frame) break;
        if (FAILED(factory->lpVtbl->CreateFormatConverter(factory, &conv)) || !conv) break;
        if (FAILED(conv->lpVtbl->Initialize(conv, (IWICBitmapSource*)frame,
                &GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
                NULL, 0.0, WICBitmapPaletteTypeCustom))) break;
        if (FAILED(conv->lpVtbl->GetSize(conv, &w, &h))) break;
        if (w == 0 || h == 0) break;
        if (w > COMPAT_IMG_MAX_DIM || h > COMPAT_IMG_MAX_DIM) break;

        {
            size_t stride = (size_t)w * 4;          // 32bpp => 天然满足 4 字节对齐
            size_t total  = stride * h;
            if (total == 0 || total > COMPAT_WMV_MAX_BYTES) break;
            pixels = (BYTE*)malloc(total);
            if (!pixels) break;
            if (FAILED(conv->lpVtbl->CopyPixels(conv, NULL,
                    (UINT)stride, (UINT)total, pixels))) {
                free(pixels);
                pixels = NULL;
                break;
            }
            CompatCompositeOnWhite(pixels, w, h);
            *outW = w;
            *outH = h;
        }
    } while (0);

    if (conv)    conv->lpVtbl->Release(conv);
    if (frame)   frame->lpVtbl->Release(frame);
    if (decoder) decoder->lpVtbl->Release(decoder);
    if (stream)  stream->lpVtbl->Release(stream);
    factory->lpVtbl->Release(factory);
    return pixels;
}

/* ---------- 把 32bpp BGRA 打成一个 WMF(\wmetafile8 里装的就是它) ----------
   与 RichEdit 自己粘贴位图后写出的格式保持同构（_pictprobe4 实测得到）：
   MM_ANISOTROPIC + WindowExt = ViewportExt + 一条 STRETCHDIB 记录。
   ⚠ 这里必须用 WMF（头 01 00 09 00 00 03）而不是 EMF——实测把 EMF 字节塞进
   \wmetafile8 会被 RichEdit 静默丢弃（_pictprobe2/3 全程 \pict x0）。

   ★ 尺寸：srcW/srcH 是位图自身的像素尺寸，dispW/dispH 是「笔记原本要显示多大」
   （由 \picw/\pich 的 0.01mm 换算而来）。这里把 WindowExt/ViewportExt 一律设成
   dispW/dispH，于是图元文件的「固有尺寸」== 目标显示尺寸：
     · RichEdit 若按固有尺寸摆放 -> 得到 dispW
     · RichEdit 若按 \picwgoal 摆放 -> 同样得到 dispW
   两种解释结果一致，避免再出现「按原始像素画 → 比目标大一倍 → 超出窗口被裁掉」
   （_fit 实测：目标 434px 的图被画成 818px）。DIB 记录里存的仍是全分辨率原图，
   由 STRETCHDIB 缩放到 dispW×dispH 再画，所以不会丢清晰度。
   实测（_fittest 用 RichEdit20W 作 Win7 替身）：修好后 434px 目标实测 418px
   （0.96，含边框/内边距误差），修复前是 818px（1.88）。 */
static BYTE* CompatBuildWmfFromBgra(const BYTE *bgra, UINT srcW, UINT srcH,
                                    UINT dispW, UINT dispH, DWORD *outLen) {
    if (!bgra || srcW == 0 || srcH == 0 || dispW == 0 || dispH == 0) return NULL;
    if (srcW > COMPAT_IMG_MAX_DIM || srcH > COMPAT_IMG_MAX_DIM) return NULL;
    if (dispW > COMPAT_IMG_MAX_DIM || dispH > COMPAT_IMG_MAX_DIM) return NULL;

    // STRETCHDIB 记录里要带一份独立的 24bpp 自下而上 DIB（全分辨率）
    size_t stride = (((size_t)srcW * 24 + 31) / 32) * 4;
    size_t dibLen = 40 + stride * (size_t)srcH;
    if (dibLen > COMPAT_META_MAX_BYTES) return NULL;
    BYTE *dib = (BYTE*)calloc(1, dibLen);
    if (!dib) return NULL;

    BITMAPINFOHEADER *bi = (BITMAPINFOHEADER*)dib;
    bi->biSize        = sizeof(BITMAPINFOHEADER);
    bi->biWidth       = (LONG)srcW;
    bi->biHeight      = (LONG)srcH;       // 正数 = 自下而上（DIB 的惯例）
    bi->biPlanes      = 1;
    bi->biBitCount    = 24;
    bi->biCompression = BI_RGB;
    bi->biSizeImage   = (DWORD)(stride * srcH);

    for (UINT y = 0; y < srcH; y++) {
        const BYTE *s = bgra + (size_t)(srcH - 1 - y) * (size_t)srcW * 4;  // 源自上而下
        BYTE *d = dib + 40 + (size_t)y * stride;
        for (UINT x = 0; x < srcW; x++) {
            d[x * 3 + 0] = s[x * 4 + 0];   // B
            d[x * 3 + 1] = s[x * 4 + 1];   // G
            d[x * 3 + 2] = s[x * 4 + 2];   // R
        }
    }

    HDC hmf = CreateMetaFileW(NULL);
    if (!hmf) { free(dib); return NULL; }
    SetMapMode(hmf, MM_ANISOTROPIC);
    SetWindowExtEx(hmf, (int)dispW, (int)dispH, NULL);
    SetViewportExtEx(hmf, (int)dispW, (int)dispH, NULL);
    {
        BITMAPINFO bmi;
        ZeroMemory(&bmi, sizeof(bmi));
        bmi.bmiHeader = *bi;
        // 逻辑框 = dispW x dispH，源位图 srcW x srcH：1 逻辑单位 = 1 设备像素，
        // 于是整幅图正好铺满 dispW x dispH 的显示区域
        StretchDIBits(hmf, 0, 0, (int)dispW, (int)dispH, 0, 0, (int)srcW, (int)srcH,
                      dib + 40, &bmi, DIB_RGB_COLORS, SRCCOPY);
    }
    HMETAFILE mf = CloseMetaFile(hmf);
    free(dib);
    if (!mf) return NULL;

    BYTE *out = NULL;
    UINT need = GetMetaFileBitsEx(mf, 0, NULL);
    if (need > 0 && need <= COMPAT_META_MAX_BYTES) {
        out = (BYTE*)malloc(need);
        if (out) {
            if (GetMetaFileBitsEx(mf, need, out) != need) {
                free(out);
                out = NULL;
            } else if (outLen) {
                *outLen = need;
            }
        }
    }
    DeleteMetaFile(mf);
    return out;
}

/* =====================================================================
   WMF 内嵌位图抽取 / 固有尺寸探测
   ---------------------------------------------------------------------
   ★ 为什么需要它（Win7 实测根因，「新粘贴的图片变成几个色块」）：
   RichEdit 3.1/4.1 把剪贴板里的位图粘贴成 \wmetafile8 时，写出的图元文件
   遵循 OLE 的 **HIMETRIC 约定**（_paste 实测，620x420 的测试图）：
       SETWINDOWEXT   (0,0)                    ← MM_TEXT 下被 GDI 忽略
       SETVIEWPORTEXT (16402,11111)            ← 620x420 px 的 0.01mm 值
       META_STRETCHDIB  源 620x420  目标 16402x11111
   RichEdit 自己显示时会按显示框缩放它，所以「刚粘贴上」看着是好的；
   而保存时我们在默认 MM_TEXT 下 PlayMetaFile 到一张 620x420 的位图上，
   GDI 按 1 单位 = 1 像素作画 → 整幅图被放大 2540/96 = 26.46 倍 →
   我们只截到原图左上角那一小块 → 存进库的是「几个色块」。
   修法：优先把记录里内嵌的 DIB 原图整个抠出来（无损、逐像素等于粘贴时的
   原图），彻底绕开图元文件映射；抠不到（纯矢量图元文件）再退回按映射缩放
   渲染（见 CompatRenderWmfToBgra）。
   ===================================================================== */

#define COMPAT_WMF_PLACEABLE_MAGIC 0x9AC6CDD7u

typedef struct { const BYTE *dib; size_t len; } CompatDibView;

/* 定位 WMF 的 METAHEADER：跳过可选的 Aldus 可放置头，校验 01 00 09 00 00 03 */
static BOOL CompatWmfHasStdHeader(const BYTE *wmf, DWORD wmfLen, size_t *outStart) {
    if (!wmf || wmfLen < 18) return FALSE;
    size_t s = 0;
    if (wmfLen >= 40 && *(const DWORD*)wmf == COMPAT_WMF_PLACEABLE_MAGIC) s = 22;
    if (s + 18 > wmfLen) return FALSE;
    if (!(wmf[s] == 0x01 && wmf[s + 1] == 0x00 && wmf[s + 2] == 0x09 &&
          wmf[s + 3] == 0x00 && wmf[s + 4] == 0x00 && wmf[s + 5] == 0x03)) return FALSE;
    if (outStart) *outStart = s + 18;
    return TRUE;
}

/* 在图元文件里找 META_STRETCHDIB / META_DIBSTRETCHBLT / META_DIBBITBLT 尾部
   内嵌的 BITMAPINFOHEADER。不写死偏移：这些记录的固定参数长度各家不同，
   直接在记录内 12..40 的偶数偏移上找 biSize==40 且自洽的头。 */
static BOOL CompatWmfFindDib(const BYTE *wmf, DWORD wmfLen, CompatDibView *out) {
    if (!out) return FALSE;
    out->dib = NULL;
    out->len = 0;

    size_t off = 0;
    if (!CompatWmfHasStdHeader(wmf, wmfLen, &off)) return FALSE;

    while (off + 6 <= wmfLen) {
        DWORD rdSize = *(const DWORD*)(wmf + off);       // 以 WORD 为单位
        WORD  fn     = *(const WORD*)(wmf + off + 4);
        if (rdSize < 3) break;
        size_t recBytes = (size_t)rdSize * 2;
        if (off + recBytes > wmfLen) recBytes = wmfLen - off;   // 容错：截到末尾

        if (fn == 0x0F43 || fn == 0x0B41 || fn == 0x0940) {
            size_t rel;
            for (rel = 12; rel <= 40 && rel + 40 <= recBytes; rel += 2) {
                const BITMAPINFOHEADER *bi =
                    (const BITMAPINFOHEADER*)(wmf + off + rel);
                if (bi->biSize != sizeof(BITMAPINFOHEADER)) continue;
                if (bi->biPlanes != 1) continue;
                int bw = (int)bi->biWidth;
                int bhd = (int)bi->biHeight;
                if (bw <= 0 || bw > 32767) continue;      // WMF 坐标都是 16 位
                if (bhd == 0 || bhd == INT_MIN) continue;
                if (bhd < 0) bhd = -bhd;
                if (bhd > 32767) continue;
                UINT bpp = bi->biBitCount;
                if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 &&
                    bpp != 24 && bpp != 32) continue;
                if (bi->biCompression != BI_RGB &&
                    bi->biCompression != BI_BITFIELDS) continue;

                size_t extra = 0;
                if (bpp <= 8) {
                    DWORD cu = bi->biClrUsed ? bi->biClrUsed : (1u << bpp);
                    if (cu > 256) cu = 256;
                    extra = (size_t)cu * 4;
                }
                if (bi->biCompression == BI_BITFIELDS) extra += 12;

                size_t rowBytes = (((size_t)bw * bpp + 31) / 32) * 4;
                if (40 + extra + rowBytes > recBytes - rel) continue;   // 至少一行

                out->dib = wmf + off + rel;
                out->len = recBytes - rel;
                return TRUE;
            }
        }
        off += recBytes;
    }
    return FALSE;
}

/* 图元文件的「固有设备尺寸」= 它自己 SETVIEWPORTEXT 的绝对值。
   HIMETRIC 约定下这个值就是 0.01mm 尺寸（620px -> 16402）。读不到返回 0。 */
static void CompatWmfNaturalSize(const BYTE *wmf, DWORD wmfLen,
                                 int *outW, int *outH) {
    if (outW) *outW = 0;
    if (outH) *outH = 0;

    size_t off = 0;
    if (!CompatWmfHasStdHeader(wmf, wmfLen, &off)) return;

    while (off + 6 <= wmfLen) {
        DWORD rdSize = *(const DWORD*)(wmf + off);
        WORD  fn     = *(const WORD*)(wmf + off + 4);
        if (rdSize < 3) break;
        size_t recBytes = (size_t)rdSize * 2;
        if (off + recBytes > wmfLen) recBytes = wmfLen - off;

        if (fn == 0x020C && recBytes >= 10) {            // META_SETVIEWPORTEXT：先 y 后 x
            short y = *(const short*)(wmf + off + 6);
            short x = *(const short*)(wmf + off + 8);
            int ax = (x < 0) ? -(int)x : (int)x;
            int ay = (y < 0) ? -(int)y : (int)y;
            if (ax > 0 && ay > 0) {
                if (outW) *outW = ax;
                if (outH) *outH = ay;
            }
            return;
        }
        off += recBytes;
    }
}

/* 颜色掩码（16bpp）归一化到 0..255 */
static BYTE CompatMaskTo8(DWORD v, DWORD mask) {
    if (!mask) return 0;
    int shift = 0;
    while (shift < 32 && !((mask >> shift) & 1u)) shift++;
    DWORD m = mask >> shift;
    if (m == 0) return 0;
    DWORD x = (v & mask) >> shift;
    return (BYTE)((x * 255u + m / 2u) / m);
}

/* ---------- 内嵌 DIB -> 32bpp BGRA（自上而下、全不透明） ----------
   支持 1/4/8bpp（调色板）、16bpp（BI_RGB 当 555、BI_BITFIELDS 用掩码）、
   24/32bpp。32bpp 的 alpha 按不透明处理 —— 与 GDI 播放图元文件时的视觉一致。 */
static BYTE* CompatDecodeDibToBgra(const BYTE *dib, size_t dibLen,
                                   UINT *outW, UINT *outH) {
    if (!dib || dibLen < 40) return NULL;

    const BITMAPINFOHEADER *bi = (const BITMAPINFOHEADER*)dib;
    if (bi->biSize != sizeof(BITMAPINFOHEADER)) return NULL;
    if ((bi->biPlanes ? bi->biPlanes : 1) != 1) return NULL;

    int bw = (int)bi->biWidth;
    int bhRaw = (int)bi->biHeight;
    if (bw <= 0 || bw > (int)COMPAT_IMG_MAX_DIM) return NULL;
    if (bhRaw == 0 || bhRaw == INT_MIN) return NULL;
    int topDown = (bhRaw < 0);
    size_t bh = (size_t)(topDown ? -bhRaw : bhRaw);
    if (bh > COMPAT_IMG_MAX_DIM) return NULL;

    UINT bpp = bi->biBitCount;
    if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32)
        return NULL;
    if (bi->biCompression != BI_RGB && bi->biCompression != BI_BITFIELDS)
        return NULL;

    size_t palEntries = 0;
    if (bpp <= 8) {
        DWORD cu = bi->biClrUsed ? bi->biClrUsed : (1u << bpp);
        if (cu > 256) cu = 256;
        palEntries = cu;
    }
    size_t extra = palEntries * 4;
    if (bi->biCompression == BI_BITFIELDS) extra += 12;

    size_t rowBytes = (((size_t)bw * bpp + 31) / 32) * 4;
    if (40 + extra + rowBytes > dibLen) return NULL;
    if (40 + extra + rowBytes * bh > dibLen) {
        bh = (dibLen - 40 - extra) / rowBytes;      // 数据不全就按可用的行算
        if (bh == 0) return NULL;
    }

    size_t total = (size_t)bw * 4 * bh;
    if (total == 0 || total > COMPAT_WMV_MAX_BYTES) return NULL;

    const BYTE *pal  = dib + 40;
    const BYTE *bits = dib + 40 + extra;

    DWORD rMask = 0, gMask = 0, bMask = 0;
    if (bpp == 16) {
        if (bi->biCompression == BI_BITFIELDS) {
            rMask = *(const DWORD*)(pal + 0);
            gMask = *(const DWORD*)(pal + 4);
            bMask = *(const DWORD*)(pal + 8);
        } else {
            rMask = 0x7C00u; gMask = 0x03E0u; bMask = 0x001Fu;   // RGB555
        }
    }

    BYTE *out = (BYTE*)malloc(total);
    if (!out) return NULL;

    for (size_t y = 0; y < bh; y++) {
        const BYTE *s = bits + (topDown ? y : (bh - 1 - y)) * rowBytes;
        BYTE *d = out + y * (size_t)bw * 4;
        for (int x = 0; x < bw; x++) {
            BYTE r = 0, g = 0, b = 0;
            switch (bpp) {
            case 1: {
                UINT idx = (s[x >> 3] >> (7 - (x & 7))) & 1u;
                if (idx < palEntries) { b = pal[idx * 4 + 0]; g = pal[idx * 4 + 1]; r = pal[idx * 4 + 2]; }
                break; }
            case 4: {
                UINT idx = (x & 1) ? (UINT)(s[x >> 1] & 0x0F) : (UINT)(s[x >> 1] >> 4);
                if (idx < palEntries) { b = pal[idx * 4 + 0]; g = pal[idx * 4 + 1]; r = pal[idx * 4 + 2]; }
                break; }
            case 8: {
                UINT idx = s[x];
                if (idx < palEntries) { b = pal[idx * 4 + 0]; g = pal[idx * 4 + 1]; r = pal[idx * 4 + 2]; }
                break; }
            case 16: {
                UINT v = *(const WORD*)(s + x * 2);
                r = CompatMaskTo8(v, rMask);
                g = CompatMaskTo8(v, gMask);
                b = CompatMaskTo8(v, bMask);
                break; }
            case 24:
                b = s[x * 3 + 0]; g = s[x * 3 + 1]; r = s[x * 3 + 2];
                break;
            default:                                  // 32bpp
                b = s[x * 4 + 0]; g = s[x * 4 + 1]; r = s[x * 4 + 2];
                break;
            }
            d[x * 4 + 0] = b; d[x * 4 + 1] = g; d[x * 4 + 2] = r; d[x * 4 + 3] = 255;
        }
    }

    *outW = (UINT)bw;
    *outH = (UINT)bh;
    return out;
}

/* ---------- 32bpp BGRA 降采样（入库前的体积兜底；不放大时不调用） ----------
   用 COLORONCOLOR（最近邻）而不是 HALFTONE：① 屏幕截图/文字类图不会被插值糊掉；
   ② 不引入中间色，PNG 明显更小 —— 在体积上限偏紧时，这比平滑更重要
   （实测同一张 434px 截图：最近邻 36KB，HALFTONE 反而更大，
   逼得兜底逻辑把图缩到 300px。以上数据出自上限 50KB 时期；每次改上限
   都应重跑一遍降采样验证，确认最坏情况仍能装下）。 */
static BYTE* CompatScaleBgra(const BYTE *src, UINT sw, UINT sh,
                             UINT dw, UINT dh) {
    if (!src || sw == 0 || sh == 0 || dw == 0 || dh == 0) return NULL;
    if (dw == sw && dh == sh) return NULL;
    if (dw > COMPAT_IMG_MAX_DIM || dh > COMPAT_IMG_MAX_DIM) return NULL;

    size_t total = (size_t)dw * 4 * (size_t)dh;
    if (total == 0 || total > COMPAT_WMV_MAX_BYTES) return NULL;

    BITMAPINFO biS, biD;
    ZeroMemory(&biS, sizeof(biS));
    biS.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    biS.bmiHeader.biWidth       = (LONG)sw;
    biS.bmiHeader.biHeight      = -(LONG)sh;         // 负数 = 自上而下
    biS.bmiHeader.biPlanes      = 1;
    biS.bmiHeader.biBitCount    = 32;
    biS.bmiHeader.biCompression = BI_RGB;
    biD = biS;
    biD.bmiHeader.biWidth  = (LONG)dw;
    biD.bmiHeader.biHeight = -(LONG)dh;

    BYTE *out = NULL;
    HDC hRef = GetDC(NULL);
    HDC hdc  = hRef ? CreateCompatibleDC(hRef) : NULL;
    if (hRef) ReleaseDC(NULL, hRef);

    if (hdc) {
        void *bits = NULL;
        HBITMAP hbm = CreateDIBSection(hdc, &biD, DIB_RGB_COLORS, &bits, NULL, 0);
        if (hbm && bits) {
            HGDIOBJ old = SelectObject(hdc, hbm);
            SetStretchBltMode(hdc, COLORONCOLOR);
            GdiFlush();
            /* StretchDIBits 返回 int，GDI_ERROR 为 (UINT)-1；按无符号比较避免
               有/无符号提升产生的 -Wsign-compare 告警与误判风险。 */
            if ((UINT)StretchDIBits(hdc, 0, 0, (int)dw, (int)dh, 0, 0, (int)sw, (int)sh,
                                    src, &biS, DIB_RGB_COLORS, SRCCOPY) != GDI_ERROR) {
                GdiFlush();
                out = (BYTE*)malloc(total);
                if (out) {
                    memcpy(out, bits, total);
                    CompatForceOpaque(out, dw, dh);
                }
            }
            GdiFlush();
            SelectObject(hdc, old);
        }
        if (hbm) DeleteObject(hbm);
        DeleteDC(hdc);
    }
    return out;
}

/* ---------- WMF -> 32bpp BGRA ----------
   hintW/hintH：调用方按 \picw/\pich（0.01mm 记法）换算出的 96dpi 像素尺寸。
   1 逻辑单位 = 1 像素铺满目标位图，所以这里不需要额外缩放。
   ⚠ HIMETRIC 约定的图元文件（RichEdit 粘贴位图写出来的那种）在 MM_TEXT 下
   播放会被放大 2540/96 倍，这里用世界变换按「固有尺寸 -> 目标尺寸」缩回来。
   调用方优先走 CompatWmfFindDib 抠原图，这里是抠不到时的兜底路径。 */
static BYTE* CompatRenderWmfToBgra(const BYTE *wmf, DWORD wmfLen,
                                   int hintW, int hintH,
                                   UINT *outW, UINT *outH) {
    if (!wmf || wmfLen < 22) return NULL;
    // METAHEADER 校验：mtType=1(内存图元文件)、mtHeaderSize=9、mtVersion=0x0300
    {
        size_t hdr = 0;
        if (!CompatWmfHasStdHeader(wmf, wmfLen, &hdr)) return NULL;
    }

    HMETAFILE hmf = SetMetaFileBitsEx(wmfLen, wmf);
    if (!hmf) return NULL;

    int pxW = hintW, pxH = hintH;
    if (pxW < 1) pxW = 1;
    if (pxH < 1) pxH = 1;
    if (pxW > COMPAT_IMG_MAX_DIM) pxW = COMPAT_IMG_MAX_DIM;
    if (pxH > COMPAT_IMG_MAX_DIM) pxH = COMPAT_IMG_MAX_DIM;

    BYTE *pixels = NULL;
    size_t total = (size_t)pxW * 4 * (size_t)pxH;
    if (total > 0 && total <= COMPAT_WMV_MAX_BYTES) {
        BITMAPINFO bi;
        ZeroMemory(&bi, sizeof(bi));
        bi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth       = pxW;
        bi.bmiHeader.biHeight      = -pxH;     // 负数 = 自上而下
        bi.bmiHeader.biPlanes      = 1;
        bi.bmiHeader.biBitCount    = 32;
        bi.bmiHeader.biCompression = BI_RGB;

        HDC hRef = GetDC(NULL);
        HDC hdc  = hRef ? CreateCompatibleDC(hRef) : NULL;
        if (hRef) ReleaseDC(NULL, hRef);

        if (hdc) {
            void *bits = NULL;
            HBITMAP hbm = CreateDIBSection(hdc, &bi, DIB_RGB_COLORS,
                                           &bits, NULL, 0);
            if (hbm && bits) {
                HGDIOBJ old = SelectObject(hdc, hbm);
                // 白底：图元文件里若含透明区，不铺白会留黑边
                {
                    RECT rcFill = { 0, 0, pxW, pxH };
                    HBRUSH hWhite = CreateSolidBrush(RGB(255, 255, 255));
                    HGDIOBJ oldBr = SelectObject(hdc, GetStockObject(NULL_BRUSH));
                    FillRect(hdc, &rcFill, hWhite);
                    SelectObject(hdc, oldBr);
                    DeleteObject(hWhite);
                }
                // HIMETRIC 约定的图元文件（固有尺寸 = 0.01mm 值）在 MM_TEXT 下
                // 播放会按 1 单位 = 1 像素作画，等于放大 2540/96 = 26.46 倍，
                // 只会截到左上角。图元文件自带的 extent 记录在 MM_TEXT 下被 GDI
                // 忽略、改不了它，所以这里用世界变换把固有尺寸压到目标尺寸。
                {
                    int natW = 0, natH = 0;
                    CompatWmfNaturalSize(wmf, wmfLen, &natW, &natH);
                    if (natW > 0 && natH > 0 && (natW != pxW || natH != pxH)) {
                        XFORM xf;
                        ZeroMemory(&xf, sizeof(xf));
                        xf.eM11 = (FLOAT)pxW / (FLOAT)natW;
                        xf.eM22 = (FLOAT)pxH / (FLOAT)natH;
                        if (SetGraphicsMode(hdc, GM_ADVANCED)) {
                            SetWorldTransform(hdc, &xf);
                        }
                    }
                }
                if (PlayMetaFile(hdc, hmf)) {
                    GdiFlush();
                    pixels = (BYTE*)malloc(total);
                    if (pixels) {
                        memcpy(pixels, bits, total);
                        // GDI 不写 alpha，必须自己置不透明（见 CompatForceOpaque）
                        CompatForceOpaque(pixels, (UINT)pxW, (UINT)pxH);
                        *outW = (UINT)pxW;
                        *outH = (UINT)pxH;
                    }
                }
                GdiFlush();
                SelectObject(hdc, old);
            }
            if (hbm) DeleteObject(hbm);
            DeleteDC(hdc);
        }
    }
    DeleteMetaFile(hmf);
    return pixels;
}

/* ---------- 32bpp BGRA -> PNG 字节流（WIC 编码器） ---------- */
static BYTE* CompatEncodeBgraToPng(const BYTE *bgra, UINT w, UINT h,
                                   DWORD *outLen) {
    if (!bgra || w == 0 || h == 0) return NULL;

    IWICImagingFactory    *factory = CompatCreateWicFactory();
    if (!factory) return NULL;

    IStream               *stream = NULL;
    IWICBitmapEncoder     *encoder = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    IPropertyBag2         *props = NULL;
    BYTE *result = NULL;

    // 转成 24bpp BGR：PNG 编码器必定支持，且比带 alpha 的 RGBA 更小
    size_t srcStride = (size_t)w * 4;
    size_t dstStride = (size_t)w * 3;
    BYTE *bgr = (BYTE*)malloc(dstStride * h);
    if (!bgr) { factory->lpVtbl->Release(factory); return NULL; }
    for (UINT y = 0; y < h; y++) {
        const BYTE *s = bgra + (size_t)y * srcStride;
        BYTE *d = bgr + (size_t)y * dstStride;
        for (UINT x = 0; x < w; x++) {
            d[x * 3 + 0] = s[x * 4 + 0];
            d[x * 3 + 1] = s[x * 4 + 1];
            d[x * 3 + 2] = s[x * 4 + 2];
        }
    }

    do {
        if (FAILED(CreateStreamOnHGlobal(NULL, TRUE, &stream)) || !stream) break;
        if (FAILED(factory->lpVtbl->CreateEncoder(factory,
                &GUID_ContainerFormatPng, NULL, &encoder)) || !encoder) break;
        if (FAILED(encoder->lpVtbl->Initialize(encoder, stream,
                WICBitmapEncoderNoCache))) break;
        if (FAILED(encoder->lpVtbl->CreateNewFrame(encoder, &frame, &props)) || !frame) break;
        if (props) props->lpVtbl->Release(props);
        props = NULL;
        if (FAILED(frame->lpVtbl->Initialize(frame, NULL))) break;
        if (FAILED(frame->lpVtbl->SetSize(frame, w, h))) break;
        {
            WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
            if (FAILED(frame->lpVtbl->SetPixelFormat(frame, &fmt))) break;
            if (!IsEqualGUID(&fmt, &GUID_WICPixelFormat24bppBGR)) break;
        }
        if (FAILED(frame->lpVtbl->WritePixels(frame, h, (UINT)dstStride,
                (UINT)(dstStride * h), bgr))) break;
        if (FAILED(frame->lpVtbl->Commit(frame))) break;
        if (FAILED(encoder->lpVtbl->Commit(encoder))) break;

        {
            STATSTG st;
            ZeroMemory(&st, sizeof(st));
            if (FAILED(stream->lpVtbl->Stat(stream, &st, STATFLAG_NONAME))) break;
            if (st.cbSize.QuadPart == 0 || st.cbSize.QuadPart > 0x7FFFFFFFu) break;

            HGLOBAL hGlobal = NULL;
            if (FAILED(GetHGlobalFromStream(stream, &hGlobal)) || !hGlobal) break;
            const BYTE *src = (const BYTE*)GlobalLock(hGlobal);
            if (!src) break;
            result = (BYTE*)malloc((size_t)st.cbSize.QuadPart);
            if (result) {
                memcpy(result, src, (size_t)st.cbSize.QuadPart);
                if (outLen) *outLen = (DWORD)st.cbSize.QuadPart;
            }
            GlobalUnlock(hGlobal);
        }
    } while (0);

    if (frame)   frame->lpVtbl->Release(frame);
    if (encoder) encoder->lpVtbl->Release(encoder);
    if (stream)  stream->lpVtbl->Release(stream);
    factory->lpVtbl->Release(factory);
    free(bgr);
    return result;
}

/* ---------- RTF 词法辅助 ---------- */
/* 累积 RTF 十进制数字时钳制到 INT_MAX，避免异常/恶意 RTF 中的超长数字
   触发有符号整数溢出（未定义行为）。 */
#define RTF_ACCUM_DIGIT(v, d) do { \
    int _d = (d); \
    if ((v) > (INT_MAX - _d) / 10) (v) = INT_MAX; \
    else (v) = (v) * 10 + _d; \
} while (0)

static BOOL CompatIsCtrlLetter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

// p 指向 '{'，返回配对 '}' 的下标，找不到返回 (size_t)-1
static size_t CompatRtfGroupEnd(const char *s, size_t start) {
    size_t depth = 0;
    size_t i = start;
    while (s[i]) {
        if (s[i] == '\\' && s[i + 1]) { i += 2; continue; }
        if (s[i] == '{') {
            depth++;
        } else if (s[i] == '}') {
            depth--;
            if (depth == 0) return i;
        }
        i++;
    }
    return (size_t)-1;
}

// p 指向 '\'，判断其后是否是给定控制字（后面不能紧跟字母）
static BOOL CompatRtfCtrlAt(const char *p, const char *word) {
    size_t n = strlen(word);
    if (p[0] != '\\') return FALSE;
    if (strncmp(p, word, n) != 0) return FALSE;
    return !CompatIsCtrlLetter(p[n]);
}

/* 单个 \pict 组的解析结果 */
typedef struct {
    BOOL  sawRasterBlip;   // \pngblip / \jpegblip / \gifblip（旧版 RichEdit 不认）
    BOOL  sawEmfBlip;      // \wmetafileN / \emfblip
    BOOL  sawDibBlip;      // \dibitmapN / \wbitmapN
    BOOL  hasPicW, hasPicH, hasGoalW, hasGoalH;
    int   picW, picH, goalW, goalH;
    CompatBuf hex;         // 图形数据的十六进制文本
} RtfPictInfo;

/* 扫描 [body, end) 内的 \pict 内容，填充 info。
   body 指向 "\pict" 的反斜杠，end 指向该组的 '}'。 */
static BOOL CompatRtfScanPict(const char *s, size_t body, size_t end,
                              RtfPictInfo *info) {
    size_t p = body;
    ZeroMemory(info, sizeof(*info));

    while (p < end) {
        char c = s[p];

        if (c == '{') {                      // 形如 {\*\picprop...} 的附加属性组，跳过
            size_t e2 = CompatRtfGroupEnd(s, p);
            if (e2 == (size_t)-1 || e2 >= end) return FALSE;
            p = e2 + 1;
            continue;
        }

        if (c == '\\') {
            size_t nameStart;
            size_t nameLen;
            char name[24];
            BOOL hasParam = FALSE;
            int param = 0;
            int sign = 1;

            if (p + 1 < end && (s[p + 1] == '\'' )) {   // \'hh 转义：非图形数据
                /* \'hh 共 4 字节（\ ' h1 h2）。只跳 3 会停在 h2 上，
                   组内已出现 blip 控制字时 h2 会被当成图像 hex 数据，整幅图错位。 */
                if (p + 3 < end) p += 4;
                else p = end;
                continue;
            }
            if (p + 1 < end && (s[p + 1] == '\\' || s[p + 1] == '{' || s[p + 1] == '}')) {
                p += 2;
                continue;
            }

            p++;                                   // 跳过反斜杠
            nameStart = p;
            while (p < end && CompatIsCtrlLetter(s[p])) p++;
            nameLen = p - nameStart;

            if (p < end && s[p] == '-') { sign = -1; p++; }
            if (p < end && s[p] >= '0' && s[p] <= '9') {
                int v = 0;
                while (p < end && s[p] >= '0' && s[p] <= '9') {
                    if (v < 100000000) v = v * 10 + (s[p] - '0');
                    p++;
                }
                param = sign * v;
                hasParam = TRUE;
            }
            if (p < end && s[p] == ' ') p++;       // 控制字后单个空格

            name[0] = 0;
            if (nameLen > 0 && nameLen < sizeof(name)) {
                memcpy(name, s + nameStart, nameLen);
                name[nameLen] = 0;
            }

            if (!_stricmp(name, "pngblip") || !_stricmp(name, "jpegblip") ||
                !_stricmp(name, "gifblip")) {
                info->sawRasterBlip = TRUE;
            } else if (!_stricmp(name, "wmetafile") || !_stricmp(name, "emfblip")) {
                info->sawEmfBlip = TRUE;
            } else if (!_stricmp(name, "dibitmap") || !_stricmp(name, "wbitmap")) {
                info->sawDibBlip = TRUE;
            } else if (hasParam) {
                if (!_stricmp(name, "picw"))      { info->picW = param; info->hasPicW = TRUE; }
                else if (!_stricmp(name, "pich")) { info->picH = param; info->hasPicH = TRUE; }
                else if (!_stricmp(name, "picwgoal")) { info->goalW = param; info->hasGoalW = TRUE; }
                else if (!_stricmp(name, "pichgoal")) { info->goalH = param; info->hasGoalH = TRUE; }
            }
            continue;
        }

        // 十六进制图形数据：只在见到 blip 控制字之后收集，避免把属性组里的
        // 文本误当数据
        if (info->sawRasterBlip || info->sawEmfBlip || info->sawDibBlip) {
            int hv = CompatHexVal(c);
            if (hv >= 0) {
                if (!CompatBufAppend(&info->hex, &c, 1)) return FALSE;
                p++;
                continue;
            }
            if (c == '\r' || c == '\n' || c == ' ' || c == '\t') { p++; continue; }
        }
        p++;
    }
    return TRUE;
}

/* ---------- 载入方向：位图 blip -> {\pict\wmetafile8...} 组 ---------- */
static BOOL CompatEmitWmfPictGroup(CompatBuf *out, const BYTE *img,
                                   size_t imgLen, const RtfPictInfo *info) {
    if (!out || !img || imgLen == 0 || !info) return FALSE;

    UINT pw = 0, ph = 0;
    BYTE *pixels = CompatDecodeImageToBgra(img, imgLen, &pw, &ph);
    if (!pixels || pw == 0 || ph == 0) { free(pixels); return FALSE; }

    // 「笔记原本要显示多大」，单位像素。\wmetafile8 的 \picw/\pich 是 0.01mm
    // 记法（_paste 实测 RichEdit 自己写的是 620px -> 16402），\picwgoal/\pichgoal
    // 是 twips；两者在库里始终一致。
    int dispW = 0, dispH = 0;
    if (info->hasPicW && info->picW > 0)
        dispW = (int)((double)info->picW * 96.0 / 2540.0 + 0.5);
    if (info->hasPicH && info->picH > 0)
        dispH = (int)((double)info->picH * 96.0 / 2540.0 + 0.5);
    if (dispW <= 0 && info->hasGoalW && info->goalW > 0) dispW = info->goalW / 15;
    if (dispH <= 0 && info->hasGoalH && info->goalH > 0) dispH = info->goalH / 15;
    if (dispW <= 0) dispW = (int)pw;
    if (dispH <= 0) dispH = (int)ph;
    if (dispW > COMPAT_IMG_MAX_DIM) dispW = COMPAT_IMG_MAX_DIM;
    if (dispH > COMPAT_IMG_MAX_DIM) dispH = COMPAT_IMG_MAX_DIM;

    int goalW = (info->hasGoalW && info->goalW > 0) ? info->goalW : dispW * 15;
    int goalH = (info->hasGoalH && info->goalH > 0) ? info->goalH : dispH * 15;
    // 图元文件的固有尺寸 == 目标显示尺寸，所以无论 RichEdit 按固有尺寸还是按
    // \picwgoal 摆放，结果都是 dispW x dispH（见 CompatBuildWmfFromBgra）
    int frameW = (int)((double)dispW * 2540.0 / 96.0 + 0.5);
    int frameH = (int)((double)dispH * 2540.0 / 96.0 + 0.5);

    DWORD encodedLen = 0;
    BYTE *encoded = CompatBuildWmfFromBgra(pixels, pw, ph,
                                           (UINT)dispW, (UINT)dispH, &encodedLen);
    free(pixels);
    if (!encoded || encodedLen == 0) { free(encoded); return FALSE; }

    char head[192];
    _snprintf_s(head, sizeof(head), _TRUNCATE,
        "{\\pict\\wmetafile8\\picw%d\\pich%d\\picwgoal%d\\pichgoal%d\r\n",
        frameW, frameH, goalW, goalH);

    BOOL ok = FALSE;
    CompatBuf group;
    ZeroMemory(&group, sizeof(group));
    if (CompatBufPuts(&group, head) &&
        CompatBufAppendHex(&group, encoded, encodedLen) &&
        CompatBufPuts(&group, "}") &&
        CompatBufAppend(out, group.buf, group.len)) ok = TRUE;
    CompatBufFree(&group);
    free(encoded);
    return ok;
}

/* ---------- 保存方向：{\pict\wmetafile8...} 组 -> {\pict\pngblip...} 组 ----------
   ★ 「新粘贴的图片切回变几个色块」的修复点：
   RichEdit 自己粘贴位图写出的图元文件是 HIMETRIC 约定（SETVIEWPORTEXT =
   0.01mm 尺寸、META_STRETCHDIB 目标 = 同一数值）。旧代码直接 PlayMetaFile 到
   dispW x dispH 的位图上，MM_TEXT 下等于按 1 单位 = 1 像素作画 → 整幅图被放大
   2540/96 = 26.46 倍 → 只截到左上角 → 入库的就是「几个色块」。
   这里改成：优先把记录里内嵌的 DIB 原图整块抠出来（无损、逐像素等于原图，
   完全不看图元文件映射）；抠不到才退回按映射缩放渲染。 */
static BOOL CompatEmitPngPictGroup(CompatBuf *out, const BYTE *wmf,
                                   size_t wmfLen, const RtfPictInfo *info) {
    if (!out || !wmf || wmfLen == 0 || wmfLen > 0xFFFFFFFFu || !info) return FALSE;

    // 「笔记原本要显示多大」，单位像素（同上：\picw 0.01mm / \picwgoal twips）
    int dispW = 0, dispH = 0;
    if (info->hasPicW && info->picW > 0)
        dispW = (int)((double)info->picW * 96.0 / 2540.0 + 0.5);
    if (info->hasPicH && info->picH > 0)
        dispH = (int)((double)info->picH * 96.0 / 2540.0 + 0.5);
    if (dispW <= 0 && info->hasGoalW && info->goalW > 0) dispW = info->goalW / 15;
    if (dispH <= 0 && info->hasGoalH && info->goalH > 0) dispH = info->goalH / 15;
    if (dispW < 0) dispW = 0;
    if (dispH < 0) dispH = 0;

    // ① 首选：把图元文件里内嵌的 DIB 原图整块抠出来存 —— 无损、逐像素等于
    //    「粘贴进来的那张图」，也等于库中既有数据的约定（库里的笔记是
    //    \picw=11483(显示 434px) 而 PNG 本身 850x468，即「存原图、显示另算」）。
    //    原图只受下面的体积上限约束，不做任何无谓的降采样。
    BYTE *pixels = NULL;
    UINT  pw = 0, ph = 0;

    CompatDibView view;
    ZeroMemory(&view, sizeof(view));
    if (CompatWmfFindDib(wmf, (DWORD)wmfLen, &view))
        pixels = CompatDecodeDibToBgra(view.dib, view.len, &pw, &ph);

    // ② 兜底：抠不到内嵌位图（纯矢量图元文件）时按映射缩放渲染
    if ((!pixels || pw == 0 || ph == 0) && dispW > 0 && dispH > 0) {
        free(pixels);
        pixels = NULL;
        int hintW = dispW, hintH = dispH;
        if (info->hasGoalW && info->goalW > 0) {
            int g = info->goalW / 15;
            if (g > 0 && g < hintW) hintW = g;
        }
        if (info->hasGoalH && info->goalH > 0) {
            int g = info->goalH / 15;
            if (g > 0 && g < hintH) hintH = g;
        }
        pixels = CompatRenderWmfToBgra(wmf, (DWORD)wmfLen, hintW, hintH, &pw, &ph);
    }
    if (!pixels || pw == 0 || ph == 0) { free(pixels); return FALSE; }

    DWORD encodedLen = 0;
    BYTE *encoded = CompatEncodeBgraToPng(pixels, pw, ph, &encodedLen);

    // ③ 体积兜底：入库有图片体积上限（超了整篇笔记都存不下去），逐级降采样
    //    重编码直到装得下。此时 \picwgoal 仍是原显示尺寸，笔记里的排版框不变。
    {
        size_t cap = (size_t)MAX_PASTE_IMAGE_BYTES - 2048;
        int guard = 0;
        while (encoded && encodedLen > cap && guard < 10) {
            UINT tw = (UINT)((double)pw * 0.7 + 0.5);
            UINT th = (UINT)((double)ph * 0.7 + 0.5);
            if (tw < 16) tw = 16;
            if (th < 16) th = 16;
            if (tw >= pw && th >= ph) break;
            BYTE *small = CompatScaleBgra(pixels, pw, ph, tw, th);
            if (!small) break;
            free(encoded);
            free(pixels);
            pixels = small; pw = tw; ph = th;
            encoded = CompatEncodeBgraToPng(pixels, pw, ph, &encodedLen);
            guard++;
        }
    }
    free(pixels);
    if (!encoded || encodedLen == 0) { free(encoded); return FALSE; }

    // \picw/\pich 写「显示尺寸」的 0.01mm 值（与 \picwgoal/15 相等，也是库里
    // 既有数据的记法；RichEdit 自己粘贴位图写的同样是 0.01mm：620px -> 16402），
    // \picwgoal/\pichgoal 保留原显示尺寸（twips）。
    // 存进去的 PNG 可以是原图尺寸、比显示尺寸大，这正是库中既有数据的样子，
    // 也保证 Load/Save 往返是不动点：反复切换笔记不会越切越小。
    int showW = (dispW > 0) ? dispW : (int)pw;
    int showH = (dispH > 0) ? dispH : (int)ph;
    int frameW = (int)((double)showW * 2540.0 / 96.0 + 0.5);
    int frameH = (int)((double)showH * 2540.0 / 96.0 + 0.5);
    int goalW  = (info->hasGoalW && info->goalW > 0) ? info->goalW : showW * 15;
    int goalH  = (info->hasGoalH && info->goalH > 0) ? info->goalH : showH * 15;

    char head[192];
    _snprintf_s(head, sizeof(head), _TRUNCATE,
        "{\\pict\\pngblip\\picw%d\\pich%d\\picwgoal%d\\pichgoal%d\r\n",
        frameW, frameH, goalW, goalH);

    BOOL ok = FALSE;
    CompatBuf group;
    ZeroMemory(&group, sizeof(group));
    if (CompatBufPuts(&group, head) &&
        CompatBufAppendHex(&group, encoded, encodedLen) &&
        CompatBufPuts(&group, "}") &&
        CompatBufAppend(out, group.buf, group.len)) ok = TRUE;
    CompatBufFree(&group);
    free(encoded);
    return ok;
}

typedef enum { COMPAT_BLIPS_TO_WMF = 0, COMPAT_BLIPS_TO_PNG = 1 } CompatBlipMode;

/* 把 RTF 里的图片组在两种表示之间互转。
   返回新分配的字符串；无需改动或失败时返回 NULL（调用方继续用原串）。 */
char* CompatRtfRewriteBlips(const char *rtf, CompatBlipMode mode) {
    if (!rtf) return NULL;
    /* Win8+（Win10/11）无需处理 */
    if (mode == COMPAT_BLIPS_TO_WMF && !RichEditNeedsImageCompat()) return NULL;

    if (!strstr(rtf, "\\pict")) return NULL;
    if (mode == COMPAT_BLIPS_TO_WMF) {
        // 载入方向：只有位图型 blip 需要转（PNG/JPEG/GIF 旧版 RichEdit 不认）
        if (!strstr(rtf, "\\pngblip") && !strstr(rtf, "\\jpegblip") &&
            !strstr(rtf, "\\gifblip")) return NULL;       // 无目标格式，快速返回
    } else {
        // 保存方向：只有图元文件需要转回 PNG
        if (!strstr(rtf, "\\wmetafile") && !strstr(rtf, "\\emfblip")) return NULL;
    }

    CompatBuf out;
    ZeroMemory(&out, sizeof(out));
    size_t n = strlen(rtf);
    size_t i = 0;
    BOOL changed = FALSE;

    while (i < n) {
        // 跳过 RTF 转义，避免把 \{ \} \\ 当成组边界
        if (rtf[i] == '\\' && rtf[i + 1] &&
            (rtf[i + 1] == '\\' || rtf[i + 1] == '{' || rtf[i + 1] == '}')) {
            if (!CompatBufAppend(&out, rtf + i, 2)) goto fail;
            i += 2;
            continue;
        }

        BOOL isPictGroup = (rtf[i] == '{' && CompatRtfCtrlAt(rtf + i + 1, "\\pict"));
        // Word 会把图片写成 {\*\shppict{\pict...}}：旧阅读器认不得 \shppict 会整组
        // 跳过，这里直接剥掉外层包装，输出最通用的裸 {\pict ...}
        BOOL isShapeWrap = FALSE;
        size_t pictOpen = 0;
        if (!isPictGroup && rtf[i] == '{' && CompatRtfCtrlAt(rtf + i + 1, "\\*")) {
            size_t probe = i + 1;
            /* Word 标准写法是 {\*\shppict{\pict...}}：必须先跳过 "\*" 再匹配
               \shppict，否则 probe 停在 "\*\shppict" 上永远匹配不上（死代码）。 */
            if (probe + 1 < n && rtf[probe] == '\\' && rtf[probe + 1] == '*') probe += 2;
            while (probe < n && (rtf[probe] == ' ' || rtf[probe] == '\r' || rtf[probe] == '\n')) probe++;
            if (CompatRtfCtrlAt(rtf + probe, "\\shppict")) {
                size_t wrapEnd = CompatRtfGroupEnd(rtf, i);
                if (wrapEnd != (size_t)-1) {
                    // 找包装组内的第一个 {\pict
                    size_t q = probe;
                    while (q < wrapEnd && !(rtf[q] == '{' && CompatRtfCtrlAt(rtf + q + 1, "\\pict"))) q++;
                    if (q < wrapEnd) {
                        size_t innerEnd = CompatRtfGroupEnd(rtf, q);
                        if (innerEnd != (size_t)-1 && innerEnd < wrapEnd + 1) {
                            isShapeWrap = TRUE;
                            pictOpen = q;
                        }
                    }
                }
            }
        }
        if (!isPictGroup && !isShapeWrap) {
            if (!CompatBufAppend(&out, rtf + i, 1)) goto fail;
            i++;
            continue;
        }

        {
            size_t open  = isShapeWrap ? pictOpen : i;
            size_t body  = open + 1;
            size_t end   = CompatRtfGroupEnd(rtf, open);
            if (end == (size_t)-1) {
                if (!CompatBufAppend(&out, rtf + i, n - i)) goto fail;
                i = n;
                break;
            }
            // 若是 shppict 包装，整段到包装组结束
            size_t consumeEnd = end;
            if (isShapeWrap) {
                size_t wrapEnd = CompatRtfGroupEnd(rtf, i);
                if (wrapEnd != (size_t)-1) consumeEnd = wrapEnd;
            }

            RtfPictInfo info;
            if (!CompatRtfScanPict(rtf, body, end, &info)) {
                CompatBufFree(&info.hex);
                if (!CompatBufAppend(&out, rtf + i, consumeEnd - i + 1)) goto fail;
                i = consumeEnd + 1;
                continue;
            }

            BOOL want = (mode == COMPAT_BLIPS_TO_WMF) ? info.sawRasterBlip
                                                      : info.sawEmfBlip;
            BOOL done = FALSE;

            if (want && info.hex.len >= 32) {
                size_t binLen = info.hex.len / 2;
                BYTE *bin = (BYTE*)malloc(binLen);
                if (bin) {
                    for (size_t k = 0; k < binLen; k++) {
                        bin[k] = (BYTE)((CompatHexVal(info.hex.buf[k * 2]) << 4) |
                                         CompatHexVal(info.hex.buf[k * 2 + 1]));
                    }

                    // 两个方向各自的「转换 + 生成 {\pict...} 组」逻辑见
                    // CompatEmitWmfPictGroup / CompatEmitPngPictGroup
                    BOOL emitted = (mode == COMPAT_BLIPS_TO_WMF)
                        ? CompatEmitWmfPictGroup(&out, bin, binLen, &info)
                        : CompatEmitPngPictGroup(&out, bin, binLen, &info);
                    if (emitted) {
                        done = TRUE;
                        changed = TRUE;
                    }
                    free(bin);
                }
            }
            CompatBufFree(&info.hex);

            if (!done) {
                if (!CompatBufAppend(&out, rtf + i, consumeEnd - i + 1)) goto fail;
            }
            i = consumeEnd + 1;

            // 剥掉 shppict 包装后，紧随其后的 {\nonshppict{\pict...}} 会重复显示，
            // 一并跳过
            if (isShapeWrap) {
                size_t save = i;
                while (i < n && (rtf[i] == ' ' || rtf[i] == '\r' || rtf[i] == '\n')) i++;
                if (i < n && rtf[i] == '{' && CompatRtfCtrlAt(rtf + i + 1, "\\nonshppict")) {
                    size_t ne = CompatRtfGroupEnd(rtf, i);
                    if (ne != (size_t)-1) i = ne + 1;
                } else {
                    i = save;
                }
            }
            continue;
        }
    }

    if (!changed || !out.buf) {
        CompatBufFree(&out);
        return NULL;
    }
    return out.buf;

fail:
    CompatBufFree(&out);
    return NULL;
}

// 载入方向：PNG/JPEG -> WMF（旧版 RichEdit 才能显示）。仅 Win7 使用。
static char* CompatRtfBlipsToWmf(const char *rtf) {
    if (!RichEditNeedsImageCompat()) return NULL;
    return CompatRtfRewriteBlips(rtf, COMPAT_BLIPS_TO_WMF);
}

// 保存方向：WMF -> PNG（避免未压缩位图体积暴涨、越过图片大小上限）。仅 Win7 使用。
static char* CompatRtfBlipsToPng(const char *rtf) {
    if (!RichEditNeedsImageCompat()) return NULL;
    return CompatRtfRewriteBlips(rtf, COMPAT_BLIPS_TO_PNG);
}

/* =====================================================================
 * Win10/11 图片占位框 DPI 归一化（仅 Win8+ 生效，Win7 侧不需要）
 *
 * 背景：RTF 的 \picw/\pich 是「1/100 毫米」物理尺寸，RichEdit 8+/10 会按
 *       **当前窗口 DPI** 把物理尺寸换算成像素，即：
 *           占位框像素 = \picw * dpi / 2540
 *       而位图内容是 GDI 按位图自身像素 1:1 绘制的。库里的笔记是在 96 DPI
 *       下记录的（\picw 与显示像素的换算系数就是 96），所以在 192 DPI 的屏
 *       上占位框被放大 2 倍，位图内容不变 → 视觉上「图缩在占位框左上角、
 *       右下露出选中高亮底色」（用户 2026-09-13 反馈）。
 *
 * 做法：把「决定占位框大小」的两组参数都按 dpi/96 的比例**除回去**，使
 *       RichEdit 按 dpi 放大后正好回到「96 DPI 下的显示尺寸」，与 Win7
 *       侧（WMF 走 HIMETRIC 固定物理尺寸）的观感一致：
 *         · \picw/\pich        —— 0.01mm 物理尺寸（HIMETRIC）
 *         · \picwgoal/\pichgoal —— twips（1/20 点，逻辑长度）
 *       实测（2026-09-13，msftedit 10.0.26100 / 192 DPI）：\picwgoal/\pichgoal
 *       才是决定占位框的参数，\picw/\pich 会被忽略；但旧版 RichEdit 可能优先
 *       用 \picw，故两组一起归一化，保证各版本行为一致。
 *
 * 安全性：
 *   · 仅在 dpi > 96 时才动手（96 DPI 下本函数直接返回 NULL，行为与基线一致）；
 *   · 只改上述 4 个控制字的数值，其余字节（含 PNG 数据）原样复制；
 *   · 任何解析失败都返回 NULL，调用方继续用原串（等价于基线行为）。
 *
 * 逆运算：CompatRtfScalePicSize(rtf, toScreen=FALSE) 做同样的解析，但把数值
 *         **乘** dpi/96，用于保存前还原成库里的 96 DPI 记法，避免「在 192 DPI
 *         机器上编辑保存一次、图片就永久变小一次」的数据劣化。
 * ===================================================================== */
static char* CompatRtfScalePicSize(const char *rtf, BOOL toScreen) {
    if (!rtf || RichEditNeedsImageCompat()) return NULL;   // Win7 走 WMF 路径，不需要
    if (!strstr(rtf, "\\picw")) return NULL;               // 无图片尺寸参数，快速返回

    /* 取编辑区 DPI（加载时按窗口 DPI 缩小到 96 DPI 记法；保存时按同一 DPI 还原） */
    HWND hRef = g_hEdit ? g_hEdit : GetFocus();
    HDC hdc = hRef ? GetDC(hRef) : GetDC(NULL);
    int dpi = hdc ? GetDeviceCaps(hdc, LOGPIXELSX) : 96;
    if (hdc) ReleaseDC(hRef, hdc);
    if (dpi <= 96) return NULL;                            // 96 DPI 及以下：不动任何字节
    if (dpi > 960) dpi = 960;                              // 防御异常 DPI

    CompatBuf out;
    ZeroMemory(&out, sizeof(out));
    size_t n = strlen(rtf);
    size_t i = 0;
    BOOL changed = FALSE;

    while (i < n) {
        /* 只处理 4 个图片尺寸控制字。注意匹配顺序必须「先长后短」：
           \picwgoal 必须在 \picw 之前判断，否则 \picw 会先吃掉前缀。
           CompatRtfCtrlAt 用 !isalpha() 判定词尾，所以 \picw11483 命中
           \picw 而 \picwgoal6510 不会误命中 \picw。 */
        if (rtf[i] == '\\' && rtf[i + 1] &&
            (rtf[i + 1] == '\\' || rtf[i + 1] == '{' || rtf[i + 1] == '}')) {
            if (!CompatBufAppend(&out, rtf + i, 2)) goto fail;
            i += 2;
            continue;
        }
        if (rtf[i] == '\\') {
            const char *w = rtf + i;
            const char *ctrl = NULL;
            size_t ctrlLen = 0;
            if (CompatRtfCtrlAt(w, "\\picwgoal")) { ctrl = "\\picwgoal"; ctrlLen = 9; }
            else if (CompatRtfCtrlAt(w, "\\pichgoal")) { ctrl = "\\pichgoal"; ctrlLen = 9; }
            else if (CompatRtfCtrlAt(w, "\\picw")) { ctrl = "\\picw"; ctrlLen = 5; }
            else if (CompatRtfCtrlAt(w, "\\pich")) { ctrl = "\\pich"; ctrlLen = 5; }
            if (ctrl) {
                size_t p = i + ctrlLen;
                size_t ds = p;
                while (p < n && rtf[p] >= '0' && rtf[p] <= '9') p++;
                if (p > ds) {
                    int val = 0;
                    for (size_t q = ds; q < p; q++) RTF_ACCUM_DIGIT(val, rtf[q] - '0');
                    /* 归一化(toScreen=FALSE)：乘 96/dpi，把 dpi 记法缩回 96 DPI 记法
                       反归一化(toScreen=TRUE)： 乘 dpi/96，还原成库里的 96 DPI 记法 */
                    double k = toScreen ? ((double)dpi / 96.0) : (96.0 / (double)dpi);
                    int nv = (int)((double)val * k + 0.5);
                    if (nv < 1) nv = 1;
                    char num[24];
                    int len = _snprintf_s(num, sizeof(num), _TRUNCATE, "%d", nv);
                    if (len < 0) goto fail;
                    if (!CompatBufAppend(&out, rtf + i, ctrlLen)) goto fail;
                    if (!CompatBufAppend(&out, num, (size_t)len)) goto fail;
                    i = p;
                    if (nv != val) changed = TRUE;
                    continue;
                }
            }
        }
        if (!CompatBufAppend(&out, rtf + i, 1)) goto fail;
        i++;
    }

    if (!changed || !out.buf) { CompatBufFree(&out); return NULL; }
    return out.buf;

fail:
    CompatBufFree(&out);
    return NULL;
}

/* 【当前未接入 —— 保留备用】
   曾经用它做「DPI 归一化」，2026-09-13 实测证明该做法错误：twips 是物理单位，
   RichEdit 随 DPI 放大 \picwgoal 是正确行为；强行 ×96/dpi 会把图片物理尺寸
   缩小（192 DPI 下缩一半）。故加载/保存两个调用点均已撤销，Win8+ 路径字节
   与基线版本完全一致。
   若将来遇到「某版本 RichEdit 只放大占位框、不放大位图内容」的机器，可在
   加载方向启用 Normalize；但必须确认该机器行为，不能默认开启。
   __attribute__((unused)) 抑制 -Wunused-function。 */
#if defined(__GNUC__)
#define AN_UNUSED_FUNC __attribute__((unused))
#else
#define AN_UNUSED_FUNC
#endif
static char* CompatRtfNormalizePicSize(const char *rtf) AN_UNUSED_FUNC;
static char* CompatRtfDenormalizePicSize(const char *rtf) AN_UNUSED_FUNC;

/* 加载用：把库里的 96 DPI 记法缩成当前屏幕 DPI 的「等效记法」。 */
static char* CompatRtfNormalizePicSize(const char *rtf) {
    return CompatRtfScalePicSize(rtf, FALSE);
}

/* 保存用：加载时的逆运算。 */
static char* CompatRtfDenormalizePicSize(const char *rtf) {
    return CompatRtfScalePicSize(rtf, TRUE);
}

/* 统一的 RTF 流入入口：旧版 RichEdit 上先做图片兼容转换。
   返回 TRUE 表示流完全成功消费。 */
static BOOL StreamRtfIntoEdit(HWND hEdit, const char *rtf, DWORD flags) {
    if (!hEdit || !rtf) return FALSE;

    char *compat = CompatRtfBlipsToWmf(rtf);
    const char *src = compat ? compat : rtf;

    RtfInBuffer in;
    ZeroMemory(&in, sizeof(in));
    EDITSTREAM es;
    ZeroMemory(&es, sizeof(es));
    in.data = src;
    in.len = strlen(src);
    in.pos = 0;
    es.dwCookie = (DWORD_PTR)&in;
    es.pfnCallback = EditStreamInCallback;
    SendMessage(hEdit, EM_STREAMIN, flags, (LPARAM)&es);

    BOOL ok = (es.dwError == 0 && in.pos == in.len);
    free(compat);
    return ok;
}

/* Win7 剪贴板带格式粘贴：剪贴板 RTF 里的 \pngblip 直接粘会整张丢图，
   这里自行取 RTF、转成 WMF 再流入。返回 TRUE 表示已自行处理。 */
static BOOL TryPasteRtfWithImageCompat(HWND hwnd) {
    if (!hwnd) return FALSE;
    if (!RichEditNeedsImageCompat()) return FALSE;

    UINT fmtRtf = RegisterClipboardFormatW(L"Rich Text Format");
    if (!fmtRtf || !IsClipboardFormatAvailable(fmtRtf)) return FALSE;

    char *rtf = NULL;
    if (OpenClipboard(g_hMainWnd)) {
        HGLOBAL hData = (HGLOBAL)GetClipboardData(fmtRtf);
        if (hData) {
            SIZE_T size = GlobalSize(hData);
            const char *data = (const char*)GlobalLock(hData);
            if (data && size > 0 && size < 64u * 1024u * 1024u) {
                rtf = (char*)malloc(size + 1);
                if (rtf) {
                    memcpy(rtf, data, size);
                    rtf[size] = 0;
                }
            }
            if (data) GlobalUnlock(hData);
        }
        CloseClipboard();
    }
    if (!rtf) return FALSE;

    char *compatRtf = CompatRtfBlipsToWmf(rtf);
    free(rtf);
    if (!compatRtf) return FALSE;   // 无需转换 -> 交回默认粘贴

    SendMessageW(hwnd, WM_SETREDRAW, FALSE, 0);
    BOOL ok = StreamRtfIntoEdit(hwnd, compatRtf, SF_RTF | SFF_SELECTION);
    SendMessageW(hwnd, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE);
    free(compatRtf);

    if (!ok) UpdateStatusBar(L"粘贴失败：图片转换异常");
    return TRUE;   // 已经接管，避免二次粘贴
}

// =====================================================================
// IRichEditOleCallback：让 RichEdit 真正持有图片对象
// ---------------------------------------------------------------------
// 实测（_pictprobe5/_pictprobe6，RichEdit 3.1 与 8.5 都验证过）：
//   不调用 EM_SETOLECALLBACK 时，RichEdit 把 \wmetafile8 图片整张丢弃
//   （流入后立刻流出 = \pict x0）；装上之后同样内容 = \pict x1 完整保留。
// 所以「PNG -> WMF」只完成了一半，这一步必不可少——它同时修掉了一个
// 更隐蔽的隐患：任何来自 Word 的 \wmetafile8 图片在旧代码里也会被静默丢弃。
// 回调只做最小实现：图片是静态对象，不需要就地激活 / 右键菜单等交互，
// 其余一律按“接受、交给 RichEdit 默认处理”返回，尽量贴近无回调时的行为。
// =====================================================================
static HRESULT STDMETHODCALLTYPE NoteOle_QueryInterface(IRichEditOleCallback *me,
        REFIID riid, LPVOID *ppvObj) {
    (void)riid;
    if (!ppvObj) return E_POINTER;
    *ppvObj = me;
    return S_OK;
}
static ULONG STDMETHODCALLTYPE NoteOle_AddRef(IRichEditOleCallback *me) {
    (void)me;
    return 2;                       // 静态实例：不进引用计数
}
static ULONG STDMETHODCALLTYPE NoteOle_Release(IRichEditOleCallback *me) {
    (void)me;
    return 1;
}
// RichEdit 新建图片 / OLE 对象时要一块 IStorage，给个内存 docfile 即可
static HRESULT STDMETHODCALLTYPE NoteOle_GetNewStorage(IRichEditOleCallback *me,
        LPSTORAGE *ppStg) {
    (void)me;
    if (!ppStg) return E_POINTER;
    return StgCreateDocfile(NULL,
        STGM_READWRITE | STGM_SHARE_EXCLUSIVE | STGM_CREATE, 0, ppStg);
}
static HRESULT STDMETHODCALLTYPE NoteOle_GetInPlaceContext(IRichEditOleCallback *me,
        LPOLEINPLACEFRAME *ppFrame, LPOLEINPLACEUIWINDOW *ppDoc,
        LPOLEINPLACEFRAMEINFO pFrameInfo) {
    (void)me; (void)ppFrame; (void)ppDoc; (void)pFrameInfo;
    return E_NOTIMPL;               // 不支持就地激活（图片用不到）
}
static HRESULT STDMETHODCALLTYPE NoteOle_ShowContainerUI(IRichEditOleCallback *me,
        WINBOOL fShow) {
    (void)me; (void)fShow;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE NoteOle_QueryInsertObject(IRichEditOleCallback *me,
        LPCLSID pclsid, LPSTORAGE pStg, LONG cp) {
    (void)me; (void)pclsid; (void)pStg; (void)cp;
    return S_OK;                    // 允许插入
}
static HRESULT STDMETHODCALLTYPE NoteOle_DeleteObject(IRichEditOleCallback *me,
        LPOLEOBJECT pOleObj) {
    (void)me; (void)pOleObj;
    return S_OK;                    // 允许删除
}
static HRESULT STDMETHODCALLTYPE NoteOle_QueryAcceptData(IRichEditOleCallback *me,
        LPDATAOBJECT pDataObj, CLIPFORMAT *pcfFormat, DWORD reco,
        WINBOOL fReally, HGLOBAL hMetaPict) {
    (void)me; (void)pDataObj; (void)pcfFormat; (void)reco; (void)fReally;
    (void)hMetaPict;
    return S_OK;                    // 一律接受，交给 RichEdit 默认处理
}
static HRESULT STDMETHODCALLTYPE NoteOle_ContextSensitiveHelp(IRichEditOleCallback *me,
        WINBOOL fEnterMode) {
    (void)me; (void)fEnterMode;
    return E_NOTIMPL;
}
static HRESULT STDMETHODCALLTYPE NoteOle_GetClipboardData(IRichEditOleCallback *me,
        CHARRANGE *pchrg, DWORD reco, LPDATAOBJECT *ppDataObj) {
    (void)me; (void)pchrg; (void)reco;
    if (ppDataObj) *ppDataObj = NULL;
    return E_NOTIMPL;
}
static HRESULT STDMETHODCALLTYPE NoteOle_GetDragDropEffect(IRichEditOleCallback *me,
        WINBOOL fDrag, DWORD grfKeyState, LPDWORD pdwEffect) {
    (void)me; (void)fDrag; (void)grfKeyState;
    // 该回调实际不被 rich edit 调用（保留给将来用）；保持拖动效果不变
    if (pdwEffect) *pdwEffect = DROPEFFECT_COPY | DROPEFFECT_MOVE;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE NoteOle_GetContextMenu(IRichEditOleCallback *me,
        WORD seltype, LPOLEOBJECT pOleObj, CHARRANGE *pchrg, HMENU *phMenu) {
    (void)me; (void)seltype; (void)pOleObj; (void)pchrg;
    if (phMenu) *phMenu = NULL;
    return E_NOTIMPL;               // 不要 RichEdit 的对象右键菜单
}

static IRichEditOleCallbackVtbl g_noteOleVtbl = {
    NoteOle_QueryInterface,
    NoteOle_AddRef,
    NoteOle_Release,
    NoteOle_GetNewStorage,
    NoteOle_GetInPlaceContext,
    NoteOle_ShowContainerUI,
    NoteOle_QueryInsertObject,
    NoteOle_DeleteObject,
    NoteOle_QueryAcceptData,
    NoteOle_ContextSensitiveHelp,
    NoteOle_GetClipboardData,
    NoteOle_GetDragDropEffect,
    NoteOle_GetContextMenu
};
static IRichEditOleCallback g_noteOleCallback = { &g_noteOleVtbl };

/* 给编辑窗装上 OLE 回调（缺了它 RichEdit 会把图元文件图片静默丢弃）。
   ⚠ 必须在编辑窗创建之后、且控件内部 TEXT SERVICES 就绪之前不做任何
   位置/滚动类 EM_* 操作——本函数只发一条 EM_SETOLECALLBACK，安全。
   普通 EDIT 控件不识别该消息，会被直接忽略。 */
static void InstallRichEditOleCallback(HWND hEdit) {
    if (!hEdit) return;
    SendMessageW(hEdit, EM_SETOLECALLBACK, 0, (LPARAM)&g_noteOleCallback);
}


// ==================== 导出选区 RTF ====================
static char* ExportSelRtf(HWND hEdit, int start, int end) {
    CHARRANGE oldSel = {0, 0};
    SendMessage(hEdit, EM_EXGETSEL, 0, (LPARAM)&oldSel);
    CHARRANGE cr = {start, end};
    SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&cr);
    RtfOutBuffer out = {0};
    out.cap = 1024 * 1024;
    out.data = (char*)malloc(out.cap);
    if (!out.data) {
        SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&oldSel);
        return NULL;
    }
    out.data[0] = 0;
    EDITSTREAM es = {0};
    es.dwCookie = (DWORD_PTR)&out;
    es.pfnCallback = EditStreamOutCallback;
    SendMessage(hEdit, EM_STREAMOUT, SF_RTF | SFF_SELECTION, (LPARAM)&es);
    SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&oldSel);
    if (out.failed || es.dwError != 0 || out.len == 0) {
        free(out.data);
        return NULL;
    }
    return out.data;
}

// ==================== 判断指定行是否是表格行 ====================
static BOOL IsLineTableRow(HWND hEdit, int line) {
    int s = (int)SendMessage(hEdit, EM_LINEINDEX, line, 0);
    int e = (int)SendMessage(hEdit, EM_LINEINDEX, line + 1, 0);
    if (e <= 0) e = GetRichEditTextLength(hEdit);
    char* rt = ExportSelRtf(hEdit, s, e);
    BOOL inTable = rt && FindCtrlWord(rt, "\\trowd") && FindCtrlWord(rt, "\\row");
    if (rt) free(rt);
    return inTable;
}

// ==================== 在光标处插入 RTF ====================
static void InsertRtfAtCaret(HWND hEdit, const char* rtf) {
    if (!hEdit || !rtf) return;
    StreamRtfIntoEdit(hEdit, rtf, SF_RTF | SFF_SELECTION);
}

// ==================== 生成整文档 RTF 表格 ====================
static char* GenerateRtfTable(int rows, int cols, int* colWidths) {
    if (rows < 1 || rows > MAX_TABLE_ROWS ||
        cols < 1 || cols > MAX_TABLE_COLUMNS) {
        return NULL;
    }

    size_t cap = 1024 + (size_t)rows * cols * 64;
    char* rtf = (char*)malloc(cap);
    if (!rtf) return NULL;
    size_t pos = 0;
    #define APPEND(...) do { \
        if (pos >= cap) goto table_append_failed; \
        int _n = _snprintf_s(rtf + pos, cap - pos, _TRUNCATE, __VA_ARGS__); \
        if (_n < 0) goto table_append_failed; \
        pos += (size_t)_n; \
    } while (0)
    APPEND("{\\rtf1\\ansi\\ansicpg65001\\deff0{\\fonttbl{\\f0\\fnil\\fcharset134 Microsoft YaHei;}}\\f0\\fs%d \\par ",
           DEFAULT_EDIT_FONT_HALF_POINTS);
    for (int r = 0; r < rows; r++) {
        APPEND("\\trowd\\trgaph40\\trleft0\\trqc");
        int acc = 0;
        int base = (g_tableTotalWidth > 0 && cols > 0) ? (g_tableTotalWidth / cols) : 3000;
        for (int c = 0; c < cols; c++) {
            int w = (colWidths && colWidths[c] > 0) ? colWidths[c] : base;
            acc += w;
            APPEND("\\cellx%d", acc);
        }
        for (int c = 0; c < cols; c++) APPEND("\\intbl \\cell ");
        APPEND("\\row");
    }
    APPEND("\\par ");
    APPEND("}");
    #undef APPEND
    return rtf;

table_append_failed:
    free(rtf);
    return NULL;
}

// ==================== 导入 RTF 到选区 ====================
static void ImportSelRtf(HWND hEdit, int start, int end, const char* fullRtf) {
    CHARRANGE cr = {start, end};
    SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&cr);
    StreamRtfIntoEdit(hEdit, fullRtf, SF_RTF | SFF_SELECTION);
}

// ==================== 同步列宽 ====================
static void SyncColWidthsFromCurrentRow(HWND hEdit) {
    int caret = GetCaretPosRich(hEdit);
    int line = SendMessage(hEdit, EM_LINEFROMCHAR, caret, 0);
    int lineStart = SendMessage(hEdit, EM_LINEINDEX, line, 0);
    int lineEnd = SendMessage(hEdit, EM_LINEINDEX, line + 1, 0);
    if (lineEnd <= 0) lineEnd = GetRichEditTextLength(hEdit);

    char* rowRtf = ExportSelRtf(hEdit, lineStart, lineEnd);
    if (!rowRtf) return;

    int absVals[MAX_TABLE_COLUMNS] = {0};
    int cols = 0;
    const char* p = rowRtf;
    while (p && cols < MAX_TABLE_COLUMNS) {
        const char* hit = FindCtrlWord(p, "\\cellx");
        if (!hit) break;
        int v = 0;
        if (sscanf(hit, "\\cellx%d", &v) == 1) {
            absVals[cols++] = v;
        }
        p = hit + 6;
    }

    if (cols > 0) {
        g_tableCols = cols;
        int prev = 0;
        for (int i = 0; i < cols; i++) {
            int w = absVals[i] - prev;
            g_tableColWidths[i] = (w > 0) ? w : absVals[i];
            prev = absVals[i];
        }
        g_tableTotalWidth = absVals[cols - 1];
    }
    free(rowRtf);
}

// ==================== 找到光标所在整个表格的起止"行号" ====================
/* 逐行导出 RTF 代价较高（每次至少分配 1MB），限制双向扫描范围，
   避免超长笔记里执行表格操作时无界循环导致界面卡死或内存耗尽。 */
#define MAX_TABLE_LINE_SCAN (MAX_TABLE_ROWS + 16)
static void GetTableLineRange(HWND hEdit, int caret, int* firstLine, int* lastLine) {
    int line = SendMessage(hEdit, EM_LINEFROMCHAR, caret, 0);
    *firstLine = *lastLine = -1;
    if (!IsLineTableRow(hEdit, line)) return;
    *firstLine = line;
    *lastLine = line;

    int scanMin = line - MAX_TABLE_LINE_SCAN;
    for (int l = line - 1; l >= 0 && l >= scanMin; l--) {
        int s = SendMessage(hEdit, EM_LINEINDEX, l, 0);
        int e = SendMessage(hEdit, EM_LINEINDEX, l + 1, 0);
        if (e <= 0) e = GetRichEditTextLength(hEdit);
        char* rt = ExportSelRtf(hEdit, s, e);
        if (rt && FindCtrlWord(rt, "\\trowd") && FindCtrlWord(rt, "\\row")) {
            *firstLine = l;
            free(rt);
        } else {
            if (rt) free(rt);
            break;
        }
    }

    int total = SendMessage(hEdit, EM_GETLINECOUNT, 0, 0);
    int scanMax = line + MAX_TABLE_LINE_SCAN;
    for (int l = line + 1; l < total && l <= scanMax; l++) {
        int s = SendMessage(hEdit, EM_LINEINDEX, l, 0);
        int e = SendMessage(hEdit, EM_LINEINDEX, l + 1, 0);
        if (e <= 0) e = GetRichEditTextLength(hEdit);
        char* rt = ExportSelRtf(hEdit, s, e);
        if (rt && FindCtrlWord(rt, "\\trowd") && FindCtrlWord(rt, "\\row")) {
            *lastLine = l;
            free(rt);
        } else {
            if (rt) free(rt);
            break;
        }
    }
}

// ==================== 获取光标当前所在表格的列索引 ====================
static int GetCaretColumn(HWND hEdit, int lineStart, int caret) {
    if (caret <= lineStart) return 0;
    int len = caret - lineStart;
    WCHAR* buf = (WCHAR*)malloc((len + 1) * sizeof(WCHAR));
    if (!buf) return 0;

    TEXTRANGEW tr;
    tr.chrg.cpMin = lineStart;
    tr.chrg.cpMax = caret;
    tr.lpstrText = buf;
    LRESULT copied = SendMessage(hEdit, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
    if (copied < 0) copied = 0;
    if (copied > len) copied = len;
    buf[copied] = 0;

    int col = 0;
    for (int i = 0; i < (int)copied; i++) {
        if (buf[i] == L'\t' || buf[i] == L'\v' || buf[i] == 0x07) {
            col++;
        }
    }
    free(buf);
    return col;
}

// ==================== 安全的 RTF 表格列修改函数 ====================
static char* ModifyTableRtf(const char* rtf, BOOL addCol, int targetCol, BOOL* pUnsupported) {
    if (pUnsupported) *pUnsupported = FALSE;
    if (!rtf) return NULL;

    // 预扫描：所有行必须结构规整
    {
        const char* q = rtf;
        while (*q) {
            const char* t = FindCtrlWord(q, "\\trowd");
            if (!t) break;
            const char* r = FindCtrlWord(t, "\\row");
            if (!r) break;
            int cx = 0, cc = 0;
            const char* s = t;
            while (s < r) {
                if (*s == '\\' && (s[1] == '\\' || s[1] == '{' || s[1] == '}')) { s += 2; continue; }
                if (strncmp(s, "\\cellx", 6) == 0) cx++;
                else if (strncmp(s, "\\cell", 5) == 0) cc++;
                s++;
            }
            if (cx == 0 || cc == 0 || cx != cc ||
                cx > MAX_TABLE_COLUMNS ||
                (addCol && cx >= MAX_TABLE_COLUMNS)) {
                if (pUnsupported) *pUnsupported = TRUE;
                return NULL;
            }
            q = r + 4;
        }
    }

    size_t len = strlen(rtf);
    if (len > SIZE_MAX - 1024 * 128) return NULL;
    size_t cap = len + 1024 * 128;
    char* newRtf = (char*)malloc(cap);
    if (!newRtf) return NULL;
    int wp = 0;
    #define SAFE_WRITE_MEMCPY(dst, dstCap, dstIdx, src, n) do { \
        if ((dstIdx) < 0 || (n) < 0 || \
            (size_t)(dstIdx) >= (dstCap) || \
            (size_t)(n) > (dstCap) - (size_t)(dstIdx)) { goto fail; } \
        memcpy((dst) + (dstIdx), (src), (n)); (dstIdx) += (int)(n); \
    } while(0)

    const char* p = rtf;
    while (*p) {
        if (strncmp(p, "\\trowd", 6) == 0) {
            const char* rowEnd = FindCtrlWord(p, "\\row");
            if (!rowEnd) {
                size_t tailLen = strlen(p);
                if ((size_t)wp + tailLen >= cap) goto fail;
                memcpy(newRtf + wp, p, tailLen);
                wp += (int)tailLen;
                break;
            }
            rowEnd += 4;

            int cellxVals[MAX_TABLE_COLUMNS];
            const char* cellxStarts[MAX_TABLE_COLUMNS];
            const char* cellxNumEnds[MAX_TABLE_COLUMNS];
            int cellxCount = 0;
            const char* lastCellxEnd = NULL;
            const char* cellStarts[MAX_TABLE_COLUMNS];
            const char* cellEnds[MAX_TABLE_COLUMNS];
            int cellCount = 0;
            const char* contentStarts[MAX_TABLE_COLUMNS];

            const char* scan = p;
            while (scan < rowEnd) {
                if (*scan == '\\' && (scan[1] == '\\' || scan[1] == '{' || scan[1] == '}')) {
                    scan += 2;
                    continue;
                }
                if (strncmp(scan, "\\cellx", 6) == 0) {
                    if (cellxCount < MAX_TABLE_COLUMNS) {
                        cellxStarts[cellxCount] = scan;
                        scan += 6;
                        int sign = 1;
                        if (*scan == '-') { sign = -1; scan++; }
                        int val = 0;
                        while (*scan >= '0' && *scan <= '9') {
                            RTF_ACCUM_DIGIT(val, *scan - '0');
                            scan++;
                        }
                        cellxVals[cellxCount] = val * sign;
                        cellxNumEnds[cellxCount] = scan;
                        cellxCount++;
                        lastCellxEnd = scan;
                    } else {
                        if (pUnsupported) *pUnsupported = TRUE;
                        goto fail;
                    }
                } else if (strncmp(scan, "\\cell", 5) == 0) {
                    if (cellCount < MAX_TABLE_COLUMNS) {
                        cellStarts[cellCount] = scan;
                        cellEnds[cellCount] = scan + 5;
                        cellCount++;
                        scan += 5;
                    } else {
                        if (pUnsupported) *pUnsupported = TRUE;
                        goto fail;
                    }
                } else {
                    scan++;
                }
            }

            if (cellxCount == 0 || cellCount == 0 || cellxCount != cellCount) {
                int copyLen = (int)(rowEnd - p);
                SAFE_WRITE_MEMCPY(newRtf, cap, wp, p, copyLen);
                p = rowEnd;
                continue;
            }

            for (int i = 0; i < cellCount; i++) {
                contentStarts[i] = (i == 0) ? lastCellxEnd : cellEnds[i - 1];
            }

            if (addCol) {
                int insertPos = targetCol + 1;
                if (insertPos < 0) insertPos = 0;
                if (insertPos > cellCount) insertPos = cellCount;

                int newColW;
                if (insertPos > 0 && insertPos < cellCount) {
                    newColW = cellxVals[insertPos] - cellxVals[insertPos - 1];
                } else if (cellCount >= 2) {
                    newColW = cellxVals[cellCount - 1] - cellxVals[cellCount - 2];
                } else if (cellCount == 1) {
                    newColW = cellxVals[0];
                } else {
                    newColW = (g_tableTotalWidth > 0) ? g_tableTotalWidth : 3000;
                }
                if (newColW <= 0) {
                    newColW = (g_tableTotalWidth > 0 && cellCount > 0)
                            ? (g_tableTotalWidth / cellCount) : 3000;
                }
                int prevW = (insertPos > 0) ? cellxVals[insertPos - 1] : 0;
                int insertW = prevW + newColW;

                int copyLen = (int)(cellxStarts[0] - p);
                SAFE_WRITE_MEMCPY(newRtf, cap, wp, p, copyLen);

                for (int i = 0; i < cellxCount; i++) {
                    if (i == insertPos) {
                        char buf[32];
                        int blen = sprintf_s(buf, sizeof(buf), "\\cellx%d", insertW);
                        SAFE_WRITE_MEMCPY(newRtf, cap, wp, buf, blen);
                    }
                    if (i > 0) {
                        copyLen = (int)(cellxStarts[i] - cellxNumEnds[i - 1]);
                        SAFE_WRITE_MEMCPY(newRtf, cap, wp, cellxNumEnds[i - 1], copyLen);
                    }
                    int val = cellxVals[i];
                    if (i >= insertPos) val += newColW;
                    char buf[32];
                    int blen = sprintf_s(buf, sizeof(buf), "\\cellx%d", val);
                    SAFE_WRITE_MEMCPY(newRtf, cap, wp, buf, blen);
                }
                if (insertPos == cellxCount) {
                    char buf[32];
                    int blen = sprintf_s(buf, sizeof(buf), "\\cellx%d", insertW);
                    SAFE_WRITE_MEMCPY(newRtf, cap, wp, buf, blen);
                }

                for (int i = 0; i < cellCount; i++) {
                    if (i == insertPos) {
                        SAFE_WRITE_MEMCPY(newRtf, cap, wp, "\\intbl \\cell ", 13);
                    }
                    copyLen = (int)(cellStarts[i] - contentStarts[i]);
                    SAFE_WRITE_MEMCPY(newRtf, cap, wp, contentStarts[i], copyLen);
                    copyLen = (int)(cellEnds[i] - cellStarts[i]);
                    SAFE_WRITE_MEMCPY(newRtf, cap, wp, cellStarts[i], copyLen);
                }
                if (insertPos == cellCount) {
                    SAFE_WRITE_MEMCPY(newRtf, cap, wp, "\\intbl \\cell ", 13);
                }

                copyLen = (int)(rowEnd - cellEnds[cellCount - 1]);
                SAFE_WRITE_MEMCPY(newRtf, cap, wp, cellEnds[cellCount - 1], copyLen);

            } else {
                if (cellCount <= 1) {
                    int copyLen = (int)(rowEnd - p);
                    SAFE_WRITE_MEMCPY(newRtf, cap, wp, p, copyLen);
                    p = rowEnd;
                    continue;
                }

                int delPos = targetCol;
                if (delPos < 0) delPos = 0;
                if (delPos >= cellCount) delPos = cellCount - 1;

                int colW = (delPos == 0) ? cellxVals[0] : (cellxVals[delPos] - cellxVals[delPos - 1]);

                int copyLen = (int)(cellxStarts[0] - p);
                SAFE_WRITE_MEMCPY(newRtf, cap, wp, p, copyLen);

                for (int i = 0; i < cellxCount; i++) {
                    if (i == delPos) continue;
                    if (i > 0) {
                        copyLen = (int)(cellxStarts[i] - cellxNumEnds[i - 1]);
                        SAFE_WRITE_MEMCPY(newRtf, cap, wp, cellxNumEnds[i - 1], copyLen);
                    }
                    int val = cellxVals[i];
                    if (i > delPos) val -= colW;
                    char buf[32];
                    int blen = sprintf_s(buf, sizeof(buf), "\\cellx%d", val);
                    SAFE_WRITE_MEMCPY(newRtf, cap, wp, buf, blen);
                }

                for (int i = 0; i < cellCount; i++) {
                    if (i == delPos) continue;
                    copyLen = (int)(cellStarts[i] - contentStarts[i]);
                    SAFE_WRITE_MEMCPY(newRtf, cap, wp, contentStarts[i], copyLen);
                    copyLen = (int)(cellEnds[i] - cellStarts[i]);
                    SAFE_WRITE_MEMCPY(newRtf, cap, wp, cellStarts[i], copyLen);
                }

                copyLen = (int)(rowEnd - cellEnds[cellCount - 1]);
                SAFE_WRITE_MEMCPY(newRtf, cap, wp, cellEnds[cellCount - 1], copyLen);
            }
            p = rowEnd;
        } else {
            if (wp + 2 >= (int)cap) goto fail;
            if (*p == '\\' && (p[1] == '\\' || p[1] == '{' || p[1] == '}')) {
                newRtf[wp++] = *p++;
                newRtf[wp++] = *p++;
            } else {
                newRtf[wp++] = *p++;
            }
        }
    }
    newRtf[wp] = 0;
    #undef SAFE_WRITE_MEMCPY
    return newRtf;

fail:
    #undef SAFE_WRITE_MEMCPY
    free(newRtf);
    if (pUnsupported) *pUnsupported = TRUE;
    return NULL;
}

// ==================== 表格行级修改（基于 RTF 直接重写） ====================
// 扫描整段表 RTF，定位所有 \trowd ... \row 块
//   addRow = TRUE  : 在第 targetRow 行之后插入新的一行（列结构 = targetRow 行）
//   addRow = FALSE : 删除第 targetRow 行
//
// 关键：新行的列宽直接从 targetRow 行的 RTF 抠出来照搬，保证与上下相邻行对齐。
static char* ModifyTableRowsRtf(const char* rtf, int targetRow, BOOL addRow) {
    if (!rtf) return NULL;
    size_t len = strlen(rtf);

    const char* rowStarts[MAX_TABLE_ROWS];
    const char* rowEnds[MAX_TABLE_ROWS];
    int rowCount = 0;
    const char* p = rtf;
    while (*p) {
        const char* t = FindCtrlWord(p, "\\trowd");
        if (!t) break;
        const char* r = FindCtrlWord(t, "\\row");
        if (!r) break;
        if (rowCount >= MAX_TABLE_ROWS) return NULL;
        rowStarts[rowCount] = t;
        rowEnds[rowCount]   = r + 4;
        rowCount++;
        p = r + 4;
    }
    if (rowCount == 0 || targetRow < 0 || targetRow >= rowCount) return NULL;
    if (addRow && rowCount >= MAX_TABLE_ROWS) return NULL;

    char newRow[4096] = {0};
    int  newRowLen = 0;
    if (addRow) {
        int firstCols = 0;
        int firstCellxAbs[MAX_TABLE_COLUMNS];
        const char* scan = rowStarts[targetRow];
        const char* scanEnd = rowEnds[targetRow];
        const char* firstCellxStart = NULL;
        const char* lastCellxEnd = NULL;

        while (scan < scanEnd) {
            if (*scan == '\\' && (scan[1] == '\\' || scan[1] == '{' || scan[1] == '}')) {
                scan += 2;
                continue;
            }
            if (strncmp(scan, "\\cellx", 6) == 0) {
                if (firstCols >= MAX_TABLE_COLUMNS) return NULL;
                if (!firstCellxStart) firstCellxStart = scan;
                const char* q = scan + 6;
                int sign = 1;
                if (*q == '-') { sign = -1; q++; }
                int v = 0;
                while (*q >= '0' && *q <= '9') { RTF_ACCUM_DIGIT(v, *q - '0'); q++; }
                firstCellxAbs[firstCols++] = v * sign;
                lastCellxEnd = q;
                scan = q;
            } else {
                scan++;
            }
        }

        if (firstCols <= 0 || !firstCellxStart || !lastCellxEnd) return NULL;

        int headLen = (int)(firstCellxStart - rowStarts[targetRow]);
        if (headLen > 0 && headLen < (int)sizeof(newRow)) {
            memcpy(newRow, rowStarts[targetRow], headLen);
            newRowLen = headLen;
        } else {
            int w0 = _snprintf_s(newRow, sizeof(newRow), _TRUNCATE,
                "\\trowd\\trgaph40\\trleft0");
            newRowLen = (w0 > 0) ? w0 : 0;
        }

        for (int c = 0; c < firstCols; c++) {
            int w = _snprintf_s(newRow + newRowLen, sizeof(newRow) - newRowLen, _TRUNCATE,
                "\\cellx%d", firstCellxAbs[c]);
            if (w < 0 || (size_t)w >= sizeof(newRow) - newRowLen) return NULL;
            newRowLen += w;
        }
        for (int c = 0; c < firstCols; c++) {
            int w = _snprintf_s(newRow + newRowLen, sizeof(newRow) - newRowLen, _TRUNCATE,
                "\\intbl \\cell ");
            if (w < 0 || (size_t)w >= sizeof(newRow) - newRowLen) return NULL;
            newRowLen += w;
        }
        {
            int w = _snprintf_s(newRow + newRowLen, sizeof(newRow) - newRowLen, _TRUNCATE,
                "\\row");
            if (w < 0 || (size_t)w >= sizeof(newRow) - newRowLen) return NULL;
            newRowLen += w;
        }
    }

    size_t cap = len + (addRow ? (size_t)newRowLen + 64 : 0) + 16;
    char* newRtf = (char*)malloc(cap);
    if (!newRtf) return NULL;
    int wp = 0;

    if (addRow) {
        int copyLen = (int)(rowEnds[targetRow] - rtf);
        memcpy(newRtf + wp, rtf, copyLen);          wp += copyLen;
        memcpy(newRtf + wp, newRow, newRowLen);     wp += newRowLen;
        const char* rest = rowEnds[targetRow];
        int restLen = (int)((rtf + len) - rest);
        memcpy(newRtf + wp, rest, restLen);         wp += restLen;
    } else {
        int copyLen = (int)(rowStarts[targetRow] - rtf);
        memcpy(newRtf + wp, rtf, copyLen);          wp += copyLen;
        const char* rest = rowEnds[targetRow];
        int restLen = (int)((rtf + len) - rest);
        memcpy(newRtf + wp, rest, restLen);         wp += restLen;
    }
    newRtf[wp] = 0;
    return newRtf;
}

// ==================== 修改当前表格列 ====================
static BOOL ModifyCurrentTableColumn(HWND hEdit, BOOL addCol) {
    int caret = GetCaretPosRich(hEdit);
    int line = SendMessage(hEdit, EM_LINEFROMCHAR, caret, 0);
    int lineStart = SendMessage(hEdit, EM_LINEINDEX, line, 0);

    int fL, lL;
    GetTableLineRange(hEdit, caret, &fL, &lL);
    if (fL < 0) {
        UpdateStatusBar(addCol ? L"光标不在表格内，无法插入列"
                               : L"光标不在表格内，无法删除列");
        return FALSE;
    }

    int targetCol = GetCaretColumn(hEdit, lineStart, caret);
    SetSelectionRich(hEdit, caret, caret);

    int tblStart = SendMessage(hEdit, EM_LINEINDEX, fL, 0);
    int tblEnd   = SendMessage(hEdit, EM_LINEINDEX, lL + 1, 0);
    if (tblEnd <= 0) tblEnd = GetRichEditTextLength(hEdit);

    char* probeRtf = ExportSelRtf(hEdit, tblStart, tblEnd);
    if (!probeRtf) {
        UpdateStatusBar(L"无法读取选区内容");
        return FALSE;
    }
    BOOL inTable = (FindCtrlWord(probeRtf, "\\trowd") != NULL) &&
                   (FindCtrlWord(probeRtf, "\\row")   != NULL);
    if (!inTable) {
        free(probeRtf);
        UpdateStatusBar(addCol ? L"光标不在表格内，无法插入列"
                               : L"光标不在表格内，无法删除列");
        return FALSE;
    }

    BOOL unsupported = FALSE;
    char* newRtf = ModifyTableRtf(probeRtf, addCol, targetCol, &unsupported);
    if (!newRtf) {
        free(probeRtf);
        UpdateStatusBar(unsupported ? L"表格超过32列、含合并单元格或复杂结构，无法安全增删列"
                                    : L"列操作失败：RTF 解析异常");
        return FALSE;
    }

    ImportSelRtf(hEdit, tblStart, tblEnd, newRtf);
    free(probeRtf);
    free(newRtf);

    SetSelectionRich(hEdit, caret, caret);
    SyncColWidthsFromCurrentRow(hEdit);
    return TRUE;
}

// ==================== 表格对话框 ====================
LRESULT CALLBACK TableInputProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    #define ID_ROW_EDIT 3001
    #define ID_COL_EDIT 3002
    switch (msg) {
        case WM_CREATE: {
            HICON hIcon = LoadIconW(GetModuleHandle(NULL), MAKEINTRESOURCEW(100));
            if (hIcon) {
                SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hIcon);
                SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hIcon);
            }
            HWND hRowLabel = CreateWindowW(L"STATIC", L"行数:", WS_CHILD | WS_VISIBLE, DPIS(10), DPIS(12), DPIS(40), DPIS(20), hwnd, NULL, NULL, NULL);
            HWND hRowEdit = CreateWindowW(L"EDIT", L"3", WS_CHILD | WS_VISIBLE | WS_BORDER, DPIS(55), DPIS(10), DPIS(60), DPIS(22), hwnd, (HMENU)ID_ROW_EDIT, NULL, NULL);
            HWND hColLabel = CreateWindowW(L"STATIC", L"列数:", WS_CHILD | WS_VISIBLE, DPIS(130), DPIS(12), DPIS(40), DPIS(20), hwnd, NULL, NULL, NULL);
            HWND hColEdit = CreateWindowW(L"EDIT", L"3", WS_CHILD | WS_VISIBLE | WS_BORDER, DPIS(175), DPIS(10), DPIS(60), DPIS(22), hwnd, (HMENU)ID_COL_EDIT, NULL, NULL);
            HWND hTOk = CreateWindowW(L"BUTTON", L"确定", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, DPIS(60), DPIS(50), DPIS(80), DPIS(28), hwnd, (HMENU)IDOK, NULL, NULL);
            HWND hTCancel = CreateWindowW(L"BUTTON", L"取消", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, DPIS(150), DPIS(50), DPIS(80), DPIS(28), hwnd, (HMENU)IDCANCEL, NULL, NULL);
            if (g_hFontMain) {
                SendMessage(hRowLabel, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessage(hRowEdit, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessage(hColLabel, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessage(hColEdit, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessage(hTOk, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessage(hTCancel, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
            }
            SetFocus(GetDlgItem(hwnd, ID_ROW_EDIT));
            return 0;
        }
        case WM_COMMAND: {
            if (LOWORD(wParam) == IDOK) {
                WCHAR buf[16];
                GetWindowTextW(GetDlgItem(hwnd, ID_ROW_EDIT), buf, 16);
                g_tableRows = _wtoi(buf);
                GetWindowTextW(GetDlgItem(hwnd, ID_COL_EDIT), buf, 16);
                g_tableCols = _wtoi(buf);
                if (g_tableRows < 1) g_tableRows = 1;
                if (g_tableRows > MAX_TABLE_ROWS) g_tableRows = MAX_TABLE_ROWS;
                if (g_tableCols < 1)   g_tableCols = 1;
                if (g_tableCols > MAX_TABLE_COLUMNS) g_tableCols = MAX_TABLE_COLUMNS;
                g_tableInputConfirmed = TRUE;
                DestroyWindow(hwnd);
                return TRUE;
            } else if (LOWORD(wParam) == IDCANCEL) {
                g_tableInputConfirmed = FALSE;
                DestroyWindow(hwnd);
                return TRUE;
            }
            break;
        }
        case WM_CLOSE:
            g_tableInputConfirmed = FALSE;
            DestroyWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
    #undef ID_ROW_EDIT
    #undef ID_COL_EDIT
}

void ShowTableDialog(HWND hwnd) {
    static BOOL reg = FALSE;
    if (!reg) {
        WNDCLASSEXW wc = {sizeof(WNDCLASSEXW), 0, TableInputProc, 0, 0, GetModuleHandle(NULL), NULL, LoadCursor(NULL, IDC_ARROW), (HBRUSH)(COLOR_WINDOW+1), NULL, L"TableInputDlg", NULL};
        if (!RegisterClassExW(&wc) &&
            GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            MessageBoxW(hwnd, L"注册表格对话框类失败。",
                        L"错误", MB_ICONERROR);
            return;
        }
        reg = TRUE;
    }
    g_tableInputConfirmed = FALSE;
    /* 每次打开对话框都清掉上一次的列宽/总宽/行列数：
       否则上次拖拽留下的非均分宽度会传染到下次插入（"大文本框"）。 */
    ZeroMemory(g_tableColWidths, sizeof(g_tableColWidths));
    g_tableTotalWidth = DEFAULT_TABLE_TOTAL_WIDTH;
    g_tableRows = 3;
    g_tableCols = 3;
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    HWND hDlg = CreateWindowExW(WS_EX_TOPMOST, L"TableInputDlg", L"插入表格", WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_VISIBLE, (sw-DPIS(300))/2, (sh-DPIS(150))/2, DPIS(290), DPIS(140), hwnd, NULL, GetModuleHandle(NULL), NULL);
    if (!hDlg) {
        MessageBoxW(hwnd, L"创建表格对话框失败。",
                    L"错误", MB_ICONERROR);
        return;
    }
    EnableWindow(hwnd, FALSE);

    MSG msg = {0};
    int getMessageResult;
    while ((getMessageResult = GetMessageW(&msg, NULL, 0, 0)) > 0) {
        if (!IsWindow(hDlg)) break;
        if (!IsDialogMessageW(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!IsWindow(hDlg)) break;
    }
    if (getMessageResult <= 0) {
        if (getMessageResult == 0) {
            PostQuitMessage((int)msg.wParam);
        }
        if (IsWindow(hDlg)) {
            DestroyWindow(hDlg);
        }
        EnableWindow(hwnd, TRUE);
        if (getMessageResult == -1) {
            MessageBoxW(hwnd, L"表格对话框消息循环发生错误。",
                        L"错误", MB_ICONERROR);
        }
        return;
    }

    EnableWindow(hwnd, TRUE);
    SetForegroundWindow(hwnd);
    SetFocus(g_hEdit);

    if (g_tableInputConfirmed) {
        /* 列宽已在对话框入口处清零，这里直接构造。 */
        char* rtf = GenerateRtfTable(g_tableRows, g_tableCols, g_tableColWidths);
        if (rtf) { 
            InsertRtfAtCaret(g_hEdit, rtf); 
            free(rtf); 
            MarkCurrentNoteDirty(); 
        }
    }
}

// ==================== 表格命令统一处理 ====================
static void DoTableCommand(HWND hwnd, int cmd) {
    if (cmd == ID_TABLE_INSERT) {
        ShowTableDialog(hwnd);

    } else if (cmd == ID_TABLE_ADD_ROW) {
        int caret = GetCaretPosRich(g_hEdit);
        int line  = SendMessage(g_hEdit, EM_LINEFROMCHAR, caret, 0);

        int fL = line, lL = line;
        GetTableLineRange(g_hEdit, caret, &fL, &lL);

        if (fL < 0) {
            UpdateStatusBar(L"光标不在表格内，无法插入行");
            return;
        }

        int tblStart = SendMessage(g_hEdit, EM_LINEINDEX, fL, 0);
        int tblEnd   = SendMessage(g_hEdit, EM_LINEINDEX, lL + 1, 0);
        if (tblEnd <= 0) tblEnd = GetRichEditTextLength(g_hEdit);

        char* tblRtf = ExportSelRtf(g_hEdit, tblStart, tblEnd);
        if (tblRtf) {
            int targetRow = line - fL;
            char* newRtf = ModifyTableRowsRtf(tblRtf, targetRow, TRUE);
            if (newRtf) {
                ImportSelRtf(g_hEdit, tblStart, tblEnd, newRtf);
                free(newRtf);
                int nc = (int)SendMessage(g_hEdit, EM_LINEINDEX, line + 1, 0);
                if (nc >= 0) SetSelectionRich(g_hEdit, nc, nc);
                UpdateStatusBar(L"已在下方插入行");
                MarkCurrentNoteDirty();
            } else {
                UpdateStatusBar(L"表格已达到200行或结构不受支持，无法插入行");
            }
            free(tblRtf);
        }

    } else if (cmd == ID_TABLE_DEL_ROW) {
        int caret = GetCaretPosRich(g_hEdit);
        int line  = SendMessage(g_hEdit, EM_LINEFROMCHAR, caret, 0);

        int fL = line, lL = line;
        GetTableLineRange(g_hEdit, caret, &fL, &lL);

        if (fL < 0) {
            UpdateStatusBar(L"光标不在表格内，无法删除行");
            return;
        }
        if (fL == lL) {
            UpdateStatusBar(L"表格至少需要保留一行，无法删除");
            return;
        }

        int tblStart = SendMessage(g_hEdit, EM_LINEINDEX, fL, 0);
        int tblEnd   = SendMessage(g_hEdit, EM_LINEINDEX, lL + 1, 0);
        if (tblEnd <= 0) tblEnd = GetRichEditTextLength(g_hEdit);

        char* tblRtf = ExportSelRtf(g_hEdit, tblStart, tblEnd);
        if (tblRtf) {
            int targetRow = line - fL;
            char* newRtf = ModifyTableRowsRtf(tblRtf, targetRow, FALSE);
            if (newRtf) {
                ImportSelRtf(g_hEdit, tblStart, tblEnd, newRtf);
                free(newRtf);
                MarkCurrentNoteDirty();

                if (line == lL) {
                    int newLastLine = lL - 1;
                    int newLineEnd  = SendMessage(g_hEdit, EM_LINEINDEX, newLastLine + 1, 0);
                    if (newLineEnd <= 0) newLineEnd = GetRichEditTextLength(g_hEdit);
                    SetSelectionRich(g_hEdit, newLineEnd, newLineEnd);
                } else {
                    SetSelectionRich(g_hEdit, caret, caret);
                }
            } else {
                UpdateStatusBar(L"表格结构不受支持，无法删除行");
            }
            free(tblRtf);
        }

    } else if (cmd == ID_TABLE_ADD_COL) {
        if (ModifyCurrentTableColumn(g_hEdit, TRUE)) {
            UpdateStatusBar(L"已在右侧插入列");
            MarkCurrentNoteDirty();
        }

    } else if (cmd == ID_TABLE_DEL_COL) {
        if (ModifyCurrentTableColumn(g_hEdit, FALSE)) {
            UpdateStatusBar(L"已删除当前列");
            MarkCurrentNoteDirty();
        }
    }
}

/* ---- 表格列宽拖拽（Win7 兜底实现）全局状态 ----
   Win10/11 的 RichEdit 8.x 自带"拖列边界调整列宽"交互，Win7 的 4.1
   没有这个交互，所以由子类过程自己实现：命中列边界 → 拖拽 → 松手改写 \cellx。
   只在旧版 RichEdit 上启用（见 TableResizeFallbackNeeded），Win10/11 交给控件自己做。 */
static BOOL g_tblDragActive   = FALSE;  // 正在拖动列边界
static HWND g_tblDragEdit     = NULL;   // 拖动发生在哪个编辑窗
static int  g_tblDragColIndex = -1;     // 拖第 colIndex 列的右边界（0 基）
static int  g_tblDragStartX   = 0;      // 按下时的客户区 x
static int  g_tblDragCurX     = 0;      // 当前客户区 x
static int  g_tblDragDrawX    = -1;     // 橡皮筋当前画在哪一列（-1=未画）
static int  g_tblDragTblStart = -1;     // 表格的文本范围（导出/回写用）
static int  g_tblDragTblEnd   = -1;
static int  g_tblDragCaret    = -1;     // 拖动前光标位置（结束后恢复）
#define TABLE_MIN_COL_TWIPS 300         // 拖拽时单列最小宽度（约 20px）

// ==================== 表格列宽拖拽（Win7 兜底实现）====================
// Win8+ 的 RichEdit 8 自带「鼠标拖列边界调列宽」；Win7 的 RichEdit 4.1 没有这个
// 交互（现代表格 API —— EM_INSERTTABLE / EM_GETTABLEPARMS / TOM2 表格接口 ——
// 都是 RichEdit 6~8 才引入的）。这里自己实现：命中列边界 → 拖拽 → 松手改写
// \cellx。仅对旧版 RichEdit 生效，Win10/11 依旧交给控件自己处理，行为零变化。

/* 解析一个 \trowd…\row 块里的所有 \cellx。
   starts[i] 指向 "\cellx" 起点，numEnds[i] 指向其数值之后。
   返回个数；超过 maxCols 返回 -1。 */
int ParseRowCellx(const char *p, const char *rowEnd,
                  const char **starts, const char **numEnds,
                  int *vals, int maxCols) {
    int n = 0;
    const char *scan = p;
    while (scan < rowEnd) {
        if (*scan == '\\' && (scan[1] == '\\' || scan[1] == '{' || scan[1] == '}')) {
            scan += 2;
            continue;
        }
        if (strncmp(scan, "\\cellx", 6) == 0) {
            if (n >= maxCols) return -1;
            starts[n] = scan;
            scan += 6;
            int sign = 1;
            if (*scan == '-') { sign = -1; scan++; }
            int val = 0;
            while (*scan >= '0' && *scan <= '9') { RTF_ACCUM_DIGIT(val, *scan - '0'); scan++; }
            vals[n] = val * sign;
            numEnds[n] = scan;
            n++;
        } else {
            scan++;
        }
    }
    return n;
}

/* 把第 colIndex 列的**右边界**（连同它后面的所有列边界）平移 deltaTwips。
   列宽 = 相邻两个 \cellx 之差，所以「挪一条边界」= 该边界及其后的 \cellx 同加
   一个偏移，其余列宽保持不变 —— 与 Word 拖列边界的行为一致。
   所有行统一用一个 delta（可行区间取各行交集），保证列边界仍然上下对齐。
   返回新分配的 RTF（调用方 free）；结构不支持或没有实际变化时返回 NULL。 */
char* ModifyTableColWidthRtf(const char* rtf, int colIndex, int deltaTwips) {
    if (!rtf || colIndex < 0 || colIndex >= MAX_TABLE_COLUMNS) return NULL;

    const char *cxStarts[MAX_TABLE_COLUMNS];
    const char *cxEnds[MAX_TABLE_COLUMNS];
    int cxVals[MAX_TABLE_COLUMNS];

    /* --- 第一遍：求所有行都允许的 delta 区间 --- */
    int lo = -1000000, hi = 1000000, rows = 0;
    {
        const char *q = rtf;
        while (*q) {
            const char *t = FindCtrlWord(q, "\\trowd");
            if (!t) break;
            const char *r = FindCtrlWord(t, "\\row");
            if (!r) break;
            r += 4;
            int n = ParseRowCellx(t, r, cxStarts, cxEnds, cxVals, MAX_TABLE_COLUMNS);
            if (n <= 0 || colIndex >= n) return NULL;
            int v = cxVals[colIndex];
            int loRow = (colIndex > 0)
                      ? (TABLE_MIN_COL_TWIPS - (v - cxVals[colIndex - 1]))
                      : (TABLE_MIN_COL_TWIPS - v);
            int hiRow = (colIndex + 1 < n)
                      ? ((cxVals[colIndex + 1] - v) - TABLE_MIN_COL_TWIPS)
                      : 1000000;
            if (loRow > lo) lo = loRow;
            if (hiRow < hi) hi = hiRow;
            rows++;
            q = r;
        }
    }
    if (rows == 0 || lo > hi) return NULL;
    if (deltaTwips < lo) deltaTwips = lo;
    if (deltaTwips > hi) deltaTwips = hi;
    if (deltaTwips == 0) return NULL;

    /* --- 第二遍：写出 --- */
    size_t len = strlen(rtf);
    if (len > SIZE_MAX - 1024 * 128) return NULL;
    size_t cap = len + 1024 * 128;
    char *newRtf = (char*)malloc(cap);
    if (!newRtf) return NULL;
    int wp = 0;
    #define CW_WRITE(dstCap, dstIdx, src, n) do { \
        if ((n) < 0 || (size_t)(dstIdx) >= (dstCap) || \
            (size_t)(n) > (dstCap) - (size_t)(dstIdx)) goto cw_fail; \
        memcpy(newRtf + (dstIdx), (src), (n)); (dstIdx) += (int)(n); \
    } while(0)

    const char *p = rtf;
    while (*p) {
        if (strncmp(p, "\\trowd", 6) == 0) {
            const char *rowEnd = FindCtrlWord(p, "\\row");
            if (!rowEnd) {
                CW_WRITE(cap, wp, p, (int)strlen(p));
                break;
            }
            rowEnd += 4;
            int n = ParseRowCellx(p, rowEnd, cxStarts, cxEnds, cxVals, MAX_TABLE_COLUMNS);
            if (n <= 0 || colIndex >= n) goto cw_fail;

            CW_WRITE(cap, wp, p, (int)(cxStarts[0] - p));
            for (int i = 0; i < n; i++) {
                if (i > 0)
                    CW_WRITE(cap, wp, cxEnds[i - 1], (int)(cxStarts[i] - cxEnds[i - 1]));
                int v = cxVals[i] + (i >= colIndex ? deltaTwips : 0);
                if (v < 1) v = 1;
                char buf[32];
                int blen = sprintf_s(buf, sizeof(buf), "\\cellx%d", v);
                if (blen <= 0) goto cw_fail;
                CW_WRITE(cap, wp, buf, blen);
            }
            CW_WRITE(cap, wp, cxEnds[n - 1], (int)(rowEnd - cxEnds[n - 1]));
            p = rowEnd;
        } else {
            CW_WRITE(cap, wp, p, 1);
            p++;
        }
    }
    newRtf[wp] = 0;
    #undef CW_WRITE
    return newRtf;

cw_fail:
    #undef CW_WRITE
    free(newRtf);
    return NULL;
}

/* 该 RichEdit 是否**缺少**原生「鼠标拖列边界调列宽」。
   判定与图片兼容层同源（msftedit.dll 文件版本 < 8 即 Win7/Vista/XP；
   读不到版本时按系统版本兜底），Win8+ 一律交给控件自己处理。 */
BOOL TableResizeFallbackNeeded(void) {
    return RichEditNeedsImageCompat();
}

/* 命中测试：客户区 (x,y) 是否落在表格某条列边界附近（±5px）。
   RichEdit 用 0x07(BEL) 标记单元格结束；cell 内容的起点就落在上一条列边界上
   （误差只有一个 \trgaph 内边距），所以用「下一个单元格的首字符」定位边界比用
   0x07 自身更准（cell 内容短时 0x07 离真边界很远）。
   命中时 *pCellIdx = 这是第几个单元格的右边界（0 基）。 */
BOOL HitTestTableColumnBoundary(HWND hEdit, int x, int y, int *pCellIdx) {
    if (!hEdit || g_tblDragActive) return FALSE;

    POINT pt;
    pt.x = x;
    pt.y = y;
    int cp = (int)SendMessage(hEdit, EM_CHARFROMPOS, 0, (LPARAM)&pt);
    if (cp < 0) return FALSE;

    int total = GetRichEditTextLength(hEdit);
    if (cp > total) cp = total;

    /* 本段落范围（一个表格行 = 一个段落） */
    int paraStart = 0, paraEnd = total;
    {
        FINDTEXTW ft;
        ft.chrg.cpMin = cp;
        ft.chrg.cpMax = 0;
        ft.lpstrText = (LPWSTR)L"\r";
        LRESULT rr = SendMessageW(hEdit, EM_FINDTEXTW, 0, (LPARAM)&ft);
        if (rr >= 0) paraStart = (int)rr + 1;
        ft.chrg.cpMin = cp;
        ft.chrg.cpMax = total;
        rr = SendMessageW(hEdit, EM_FINDTEXTW, FR_DOWN, (LPARAM)&ft);
        if (rr >= 0) paraEnd = (int)rr;
    }
    if (paraEnd <= paraStart) return FALSE;

    /* 逐个单元格结束符定位列边界 */
    int foundIdx = -1, bestDist = 9;
    int scan = paraStart, idx = 0;
    while (scan < paraEnd) {
        FINDTEXTW ft;
        ft.chrg.cpMin = scan;
        ft.chrg.cpMax = paraEnd;
        ft.lpstrText = (LPWSTR)L"\x07";
        LRESULT rr = SendMessageW(hEdit, EM_FINDTEXTW, FR_DOWN, (LPARAM)&ft);
        if (rr < 0) break;
        int cellPos = (int)rr;

        int probe = cellPos + 1;          /* 下一个单元格的首字符 ≈ 本条列边界 */
        if (probe <= paraEnd) {
            /* EM_POSFROMCHAR: Win10+ 上 wParam=0 即返回 LRESULT=MAKELONG(x,y)
               直接读 LOWORD 是像素；Win7 RichEdit 4.1 不接受 wParam=0，
               会返回 cp 而非像素。必须传 POINT 指针才能拿到真实像素。 */
            POINT ptProbe;
            SendMessage(hEdit, EM_POSFROMCHAR, (WPARAM)&ptProbe, (LPARAM)probe);
            int bx = ptProbe.x;
            int d = x - bx;
            if (d < 0) d = -d;
            if (d < bestDist) { bestDist = d; foundIdx = idx; }
        }
        idx++;
        scan = cellPos + 1;
    }
    if (foundIdx < 0) return FALSE;
    if (pCellIdx) *pCellIdx = foundIdx;
    return TRUE;
}

/* 拖动时的橡皮筋（R2_NOT，画两次即擦除） */
void TableResizeEraseRubber(HWND hEdit) {
    if (g_tblDragDrawX < 0) return;
    HDC hdc = GetDC(hEdit);
    if (!hdc) { g_tblDragDrawX = -1; return; }
    RECT rc;
    GetClientRect(hEdit, &rc);
    int oldRop = SetROP2(hdc, R2_NOT);
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(0, 0, 0));
    HGDIOBJ oldPen = pen ? SelectObject(hdc, pen) : NULL;
    MoveToEx(hdc, g_tblDragDrawX, 0, NULL);
    LineTo(hdc, g_tblDragDrawX, rc.bottom);
    if (oldPen) SelectObject(hdc, oldPen);
    if (pen) DeleteObject(pen);
    SetROP2(hdc, oldRop);
    ReleaseDC(hEdit, hdc);
    g_tblDragDrawX = -1;
}

void TableResizeDrawRubber(HWND hEdit, int x, BOOL eraseOnly) {
    HDC hdc = GetDC(hEdit);
    if (!hdc) return;
    RECT rc;
    GetClientRect(hEdit, &rc);
    int oldRop = SetROP2(hdc, R2_NOT);
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(0, 0, 0));
    HGDIOBJ oldPen = pen ? SelectObject(hdc, pen) : NULL;
    if (g_tblDragDrawX >= 0 && g_tblDragDrawX != x) {   /* 擦旧 */
        MoveToEx(hdc, g_tblDragDrawX, 0, NULL);
        LineTo(hdc, g_tblDragDrawX, rc.bottom);
        g_tblDragDrawX = -1;
    }
    if (!eraseOnly) {
        MoveToEx(hdc, x, 0, NULL);
        LineTo(hdc, x, rc.bottom);
        g_tblDragDrawX = x;
        g_tblDragCurX = x;      /* 当前拖动位置在这里统一维护 */
    }
    if (oldPen) SelectObject(hdc, oldPen);
    if (pen) DeleteObject(pen);
    SetROP2(hdc, oldRop);
    ReleaseDC(hEdit, hdc);
}

BOOL TableResizeBegin(HWND hEdit, int colIndex, int x) {
    int caret = GetCaretPosRich(hEdit);
    int line = (int)SendMessage(hEdit, EM_LINEFROMCHAR, caret, 0);
    int fL = line, lL = line;
    GetTableLineRange(hEdit, caret, &fL, &lL);
    if (fL < 0) return FALSE;

    int tblStart = (int)SendMessage(hEdit, EM_LINEINDEX, fL, 0);
    int tblEnd = (int)SendMessage(hEdit, EM_LINEINDEX, lL + 1, 0);
    if (tblEnd <= 0) tblEnd = GetRichEditTextLength(hEdit);
    if (tblStart < 0 || tblEnd <= tblStart) return FALSE;

    g_tblDragActive = TRUE;
    g_tblDragEdit = hEdit;
    g_tblDragColIndex = colIndex;
    g_tblDragStartX = x;
    g_tblDragCurX = x;
    g_tblDragDrawX = -1;
    g_tblDragTblStart = tblStart;
    g_tblDragTblEnd = tblEnd;
    g_tblDragCaret = caret;
    SetCapture(hEdit);
    return TRUE;
}

/* 结束拖拽：commit=TRUE 时按位移改写 \cellx；FALSE 时原样放弃。 */
void TableResizeEnd(HWND hEdit, BOOL commit) {
    BOOL active = g_tblDragActive;
    int colIndex = g_tblDragColIndex;
    int deltaPx = g_tblDragCurX - g_tblDragStartX;
    int tblStart = g_tblDragTblStart, tblEnd = g_tblDragTblEnd, caret = g_tblDragCaret;

    TableResizeEraseRubber(hEdit);
    g_tblDragActive = FALSE;
    g_tblDragEdit = NULL;
    g_tblDragColIndex = -1;
    g_tblDragTblStart = g_tblDragTblEnd = -1;
    g_tblDragCaret = -1;

    if (!active) return;
    if (!commit || (deltaPx > -3 && deltaPx < 3) ||
        colIndex < 0 || tblStart < 0 || tblEnd <= tblStart) {
        if (caret >= 0) SetSelectionRich(hEdit, caret, caret);
        return;
    }

    int dpi = 0;
    HDC hdc = GetDC(hEdit);
    if (hdc) { dpi = GetDeviceCaps(hdc, LOGPIXELSX); ReleaseDC(hEdit, hdc); }
    if (dpi <= 0) dpi = 96;
    int deltaTwips = MulDiv(deltaPx, 1440, dpi);

    char *tblRtf = ExportSelRtf(hEdit, tblStart, tblEnd);
    if (tblRtf) {
        char *newRtf = ModifyTableColWidthRtf(tblRtf, colIndex, deltaTwips);
        if (newRtf) {
            /* Win7 RichEdit 4.1 上：在 Win10/11 里 SFF_SELECTION 一发即改写；
               4.1 偶尔需要显式把旧选区清空再灌入，否则 \trowd 边界会与
               原段落错位并被静默丢弃。 */
            CHARRANGE oldSel2 = {0, 0};
            SendMessage(hEdit, EM_EXGETSEL, 0, (LPARAM)&oldSel2);
            CHARRANGE cr2 = {tblStart, tblEnd};
            SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&cr2);
            SendMessage(hEdit, EM_REPLACESEL, 0, (LPARAM)"");
            StreamRtfIntoEdit(hEdit, newRtf, SF_RTF | SFF_SELECTION);
            SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&oldSel2);
            free(newRtf);
            MarkCurrentNoteDirty();
            UpdateStatusBar(L"已调整列宽");
        } else {
            UpdateStatusBar(L"该表格结构不支持调整列宽");
        }
        free(tblRtf);
    } else {
        UpdateStatusBar(L"列宽调整失败：无法导出表格 RTF");
    }
    if (caret >= 0) SetSelectionRich(hEdit, caret, caret);
}

/* 把编辑区的右键菜单“补发”给主窗口。
   ------------------------------------------------------------------
   背景（实测结论，RichEdit 3.1 与 8.5 行为一致）：
     不装 IRichEditOleCallback 时，RichEdit 在右键后会向父窗口发
     WM_CONTEXTMENU，菜单由主窗口的 WndProc 弹出；
     **装上回调之后 RichEdit 不再发这条消息**（与 GetContextMenu 返回
     E_NOTIMPL / S_FALSE / S_OK+NULL 都无关），右键于是完全没反应。
     而该回调是“图元文件图片不被静默丢弃”的前提，必须保留。
   所以这里由子类过程代发一次，复用主窗口既有的全部菜单逻辑。
   400ms 防抖：万一某个 RichEdit 版本仍会自行发送，也不至于弹两个菜单。 */
static void ForwardEditContextMenu(HWND hEdit) {
    if (!g_hMainWnd || !hEdit) return;
    if (g_ctxMenuOpening) return;
    DWORD now = GetTickCount();
    if ((DWORD)(now - g_lastCtxMenuTick) <= 400) return;
    POINT pt;
    GetCursorPos(&pt);
    g_ctxMenuOpening = TRUE;
    SendMessageW(g_hMainWnd, WM_CONTEXTMENU, (WPARAM)hEdit,
                 MAKELPARAM(pt.x, pt.y));
    g_ctxMenuOpening = FALSE;
}


// ==================== 编辑区子类化 ====================
/* ---- 编辑框竖向滚动条箭头宽度修正 ----
   高 DPI 下 msftedit 的经典滚动条（SetWindowTheme 关闭主题后）箭头按钮仍按
   96-DPI 的 16px 绘制并靠左，而滚动条本体按系统 DPI 为 34px，右侧留出空白，
   宽度明显不协调。这里按滚动条实际宽度重绘上下箭头（三角形居中），并把扩大
   后的箭头区域点击映射为逐行滚动；其余部分（滑块拖动、翻页）仍走原生处理。 */
#define IDT_EDITSB_REPEAT  2000
static UINT g_editSbRepeatDir = 0;   /* SB_LINEUP / SB_LINEDOWN，0 表示未重复 */

/* 取得窗口 DC 坐标系下的上/下箭头按钮矩形（宽 = 滚动条实际宽，三角形居中） */
static BOOL GetEditVScrollArrowRects(HWND hwnd, RECT *up, RECT *down, BOOL *unavailable) {
    SCROLLBARINFO sbi;
    memset(&sbi, 0, sizeof(sbi));
    sbi.cbSize = sizeof(sbi);
    if (!GetScrollBarInfo(hwnd, OBJID_VSCROLL, &sbi)) return FALSE;
    if (sbi.rgstate[0] & STATE_SYSTEM_INVISIBLE) return FALSE;
    int w = sbi.rcScrollBar.right - sbi.rcScrollBar.left;
    int h = sbi.rcScrollBar.bottom - sbi.rcScrollBar.top;
    int bh = sbi.dxyLineButton;
    if (w <= 0 || h <= 0 || bh <= 0 || bh * 2 >= h) return FALSE;
    RECT wr;
    GetWindowRect(hwnd, &wr);
    int x0 = sbi.rcScrollBar.left - wr.left;
    int y0 = sbi.rcScrollBar.top - wr.top;
    SetRect(up, x0, y0, x0 + w, y0 + bh);
    SetRect(down, x0, y0 + h - bh, x0 + w, y0 + h);
    if (unavailable) *unavailable = (sbi.rgstate[0] & STATE_SYSTEM_UNAVAILABLE) != 0;
    return TRUE;
}

static void PaintEditVScrollArrows(HWND hwnd) {
    RECT up, down;
    BOOL unavail = FALSE;
    if (!GetEditVScrollArrowRects(hwnd, &up, &down, &unavail)) return;
    HDC hdc = GetWindowDC(hwnd);
    if (!hdc) return;
    UINT state = unavail ? DFCS_INACTIVE : 0;
    DrawFrameControl(hdc, &up, DFC_SCROLL, DFCS_SCROLLUP | state);
    DrawFrameControl(hdc, &down, DFC_SCROLL, DFCS_SCROLLDOWN | state);
    ReleaseDC(hwnd, hdc);
}

LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                  UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
{
    (void)uIdSubclass;
    (void)dwRefData;

    /* 重绘上下箭头：与滚动条同宽，三角形自动居中 */
    if (msg == WM_NCPAINT) {
        LRESULT r = DefSubclassProc(hwnd, msg, wParam, lParam);
        PaintEditVScrollArrows(hwnd);
        return r;
    }
    /* 扩大后的箭头区域（含原先的空白）点击 → 逐行滚动，按住可连续滚动 */
    if (msg == WM_NCLBUTTONDOWN) {
        RECT up, down;
        BOOL unavail = FALSE;
        POINT pt;
        GetCursorPos(&pt);
        RECT wr;
        GetWindowRect(hwnd, &wr);
        POINT local = { pt.x - wr.left, pt.y - wr.top };
        if (GetEditVScrollArrowRects(hwnd, &up, &down, &unavail) && !unavail) {
            UINT dir = 0;
            if (PtInRect(&up, local)) dir = SB_LINEUP;
            else if (PtInRect(&down, local)) dir = SB_LINEDOWN;
            if (dir) {
                g_editSbRepeatDir = dir;
                SendMessageW(hwnd, WM_VSCROLL, MAKEWPARAM(dir, 0), 0);
                SetTimer(hwnd, IDT_EDITSB_REPEAT, 120, NULL);
                return 0;
            }
        }
    }
    if (msg == WM_TIMER && wParam == IDT_EDITSB_REPEAT) {
        if (g_editSbRepeatDir && (GetAsyncKeyState(VK_LBUTTON) & 0x8000)) {
            SendMessageW(hwnd, WM_VSCROLL, MAKEWPARAM(g_editSbRepeatDir, 0), 0);
        } else {
            KillTimer(hwnd, IDT_EDITSB_REPEAT);
            g_editSbRepeatDir = 0;
        }
        return 0;
    }
    if (msg == WM_NCLBUTTONUP || msg == WM_LBUTTONUP || msg == WM_CANCELMODE ||
        msg == WM_CAPTURECHANGED) {
        if (g_editSbRepeatDir) {
            KillTimer(hwnd, IDT_EDITSB_REPEAT);
            g_editSbRepeatDir = 0;
        }
    }

    if (msg == WM_PASTE) {
        if (GetWindowLongW(hwnd, GWL_STYLE) & ES_READONLY) {
            UpdateStatusBar(L"当前笔记为只读模式，无法粘贴内容");
            return 0;
        }
        DWORD oversizedBytes = 0;
        if (ClipboardHasOversizedImage(g_hMainWnd, &oversizedBytes)) {
            WCHAR msgBuf[256];
            UINT textFormat = 0;
            if (IsClipboardFormatAvailable(CF_UNICODETEXT)) {
                textFormat = CF_UNICODETEXT;
            } else if (IsClipboardFormatAvailable(CF_TEXT)) {
                textFormat = CF_TEXT;
            }

            if (textFormat != 0) {
                swprintf(msgBuf, _countof(msgBuf),
                         L"剪贴板中的图片大小为 %.1f KB，超过 %d KB 限制。\n\n已自动剥离图片，仅粘贴纯文本。",
                         oversizedBytes / 1024.0, MAX_PASTE_IMAGE_BYTES / 1024);
                MessageBoxW(g_hMainWnd, msgBuf, L"图片过大", MB_OK | MB_ICONWARNING);
                UpdateStatusBar(L"图片过大，已仅粘贴纯文本");
                SendMessage(hwnd, EM_PASTESPECIAL, textFormat, 0);
            } else {
                swprintf(msgBuf, _countof(msgBuf),
                         L"剪贴板中的图片大小为 %.1f KB，超过 %d KB 限制，且不包含可粘贴文本。",
                         oversizedBytes / 1024.0, MAX_PASTE_IMAGE_BYTES / 1024);
                MessageBoxW(g_hMainWnd, msgBuf, L"无法粘贴图片", MB_OK | MB_ICONWARNING);
                UpdateStatusBar(L"图片过大且无文本，已拒绝粘贴");
            }
            return 0;
        }
        // Win7 的 RichEdit 4.1 无 PNG/JPEG 解码能力：剪贴板若带 RTF 且其中是
        // \pngblip，交给默认粘贴会整张丢图。这里自行取 RTF、转成 WMF 再流入。
        if (TryPasteRtfWithImageCompat(hwnd)) {
            return 0;
        }
    }

    if (msg == WM_SYSKEYDOWN && wParam == VK_LEFT && (GetKeyState(VK_MENU) & 0x8000)) {
        PostMessageW(g_hMainWnd, WM_INTLINK_BACK, 0, 0);
        return 0;
    }

    if (msg == WM_KEYDOWN && wParam == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
        SelectAllRich(hwnd);
        return 0;
    }

    // 待办事项：Enter 自动续接下一个 ☐
    // 探测（IsTodoLinePrefix）为纯读取，不改变选区，未命中时控件正常处理回车
    if (msg == WM_KEYDOWN && wParam == VK_RETURN &&
        !(GetKeyState(VK_SHIFT) & 0x8000) &&
        !(GetWindowLongW(hwnd, GWL_STYLE) & ES_READONLY)) {
        if (HandleTodoEnter(hwnd)) {
            return 0;
        }
    }

    // ---- 表格列宽拖拽（仅旧版 RichEdit 需要，Win8+ 控件自带，见函数注释）----
    if (TableResizeFallbackNeeded() &&
        !(GetWindowLongW(hwnd, GWL_STYLE) & ES_READONLY)) {

        // 悬停在列边界上时给出左右箭头，让用户知道这里可以拖
        if (msg == WM_SETCURSOR && LOWORD(lParam) == HTCLIENT && !g_tblDragActive) {
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            if (HitTestTableColumnBoundary(hwnd, pt.x, pt.y, NULL)) {
                SetCursor(LoadCursor(NULL, IDC_SIZEWE));
                return TRUE;
            }
        }

        // 在列边界上按下左键 → 进入拖拽（必须 return 0，否则控件会当成选文本）
        if (msg == WM_LBUTTONDOWN && !g_tblDragActive) {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            int col = -1;
            if (HitTestTableColumnBoundary(hwnd, x, y, &col) &&
                TableResizeBegin(hwnd, col, x)) {
                SetCursor(LoadCursor(NULL, IDC_SIZEWE));
                return 0;
            }
        }

        if (msg == WM_MOUSEMOVE && g_tblDragActive && hwnd == g_tblDragEdit) {
            TableResizeDrawRubber(hwnd, GET_X_LPARAM(lParam), FALSE);
            return 0;
        }

        if (msg == WM_LBUTTONUP && g_tblDragActive && hwnd == g_tblDragEdit) {
            /* Win7 上若先 ReleaseCapture() 会同步收到 WM_CAPTURECHANGED，
               其中的 TableResizeEnd(FALSE) 路径会把 g_tblDragActive 重置，
               紧接着真正的提交 TableResizeEnd(TRUE) 就被 if(!active) return
               吞掉，列宽任何情况下都不生效。先 commit，最后再释放捕获。 */
            TableResizeEnd(hwnd, TRUE);
            if (GetCapture() == hwnd) ReleaseCapture();
            return 0;
        }

        // 捕获被别人抢走 / 失焦：放弃这次拖动
        if ((msg == WM_CAPTURECHANGED || msg == WM_KILLFOCUS) &&
            g_tblDragActive && hwnd == g_tblDragEdit) {
            TableResizeEnd(hwnd, FALSE);
        }
    }

    // 待办事项：点击☐或其左侧缩进区域切换完成/未完成
    // 关键：探测路径只做只读查询（EM_CHARFROMPOS / EM_EXLINEFROMCHAR /
    // EM_LINEINDEX / EM_GETTEXTRANGE），绝不移动选区，不干扰 msftedit
    // 对本次点击自身的命中测试；非待办行前缀时原样透传给控件
    if (msg == WM_LBUTTONDOWN &&
        !(GetWindowLongW(hwnd, GWL_STYLE) & ES_READONLY)) {
        POINT pt;
        pt.x = GET_X_LPARAM(lParam);
        pt.y = GET_Y_LPARAM(lParam);
        LRESULT res = SendMessage(hwnd, EM_CHARFROMPOS, 0, (LPARAM)&pt);
        int charPos = (int)res;
        if (charPos >= 0) {
            long line = SendMessage(hwnd, EM_EXLINEFROMCHAR, 0, charPos);
            long lineStart = SendMessage(hwnd, EM_LINEINDEX, line, 0);
            if (lineStart >= 0 && IsTodoLinePrefix(hwnd, lineStart, NULL)) {
                int boxPos = lineStart + TODO_INDENT;
                if (charPos >= lineStart && charPos <= boxPos) {
                    ToggleTodoCheckbox(hwnd, boxPos);
                    return 0;
                }
            }
        }
    }

    if (msg == WM_LBUTTONDBLCLK) {
        POINT pt;
        WCHAR line[1024];
        int charPos;

        pt.x = GET_X_LPARAM(lParam);
        pt.y = GET_Y_LPARAM(lParam);

        {
            LRESULT charFromPos = SendMessage(hwnd, EM_CHARFROMPOS, 0, (LPARAM)&pt);
            charPos = (int)charFromPos;
        }
        if (charPos < 0) {
            return DefSubclassProc(hwnd, msg, wParam, lParam);
        }

        if (ExtractRealTextLineAtClick(hwnd, charPos, line, _countof(line))) {
            if (TryOpenInsertedFileLine(line)) {
                return 0;
            }
        }

        /* 方括号内部链接 [笔记标题]：双击跳转（附件行判定在前，行为不变） */
        if (TryOpenBracketLinkAt(hwnd, charPos)) {
            return 0;
        }
    }

    // ---- Win7 图片兼容：装了 OLE 回调后 RichEdit 不再向父窗口发 WM_CONTEXTMENU，
    //      右键菜单由这里补发（Win10 未装回调，原生路径不变）----
    if (msg == WM_RBUTTONUP) {
        LRESULT r = DefSubclassProc(hwnd, msg, wParam, lParam);
        if (RichEditNeedsImageCompat()) ForwardEditContextMenu(hwnd);
        return r;
    }
    // 键盘菜单键（VK_APPS）同样补发，保证键盘也能唤出菜单
    if (msg == WM_KEYDOWN && wParam == VK_APPS) {
        LRESULT r = DefSubclassProc(hwnd, msg, wParam, lParam);
        if (RichEditNeedsImageCompat()) ForwardEditContextMenu(hwnd);
        return r;
    }

    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

static void CancelSearchDebounceTimer(void) {
    if (g_hMainWnd && g_searchDebounceTimerId != 0) {
        KillTimer(g_hMainWnd, g_searchDebounceTimerId);
    }
    g_searchDebounceTimerId = 0;
}

static void ScheduleSearchDebounceTimer(void) {
    CancelSearchDebounceTimer();
    if (!g_hMainWnd) return;

    g_nextSearchDebounceTimerId++;
    if (g_nextSearchDebounceTimerId <= IDT_SEARCH_DEBOUNCE_BASE) {
        g_nextSearchDebounceTimerId = IDT_SEARCH_DEBOUNCE_BASE + 1;
    }

    g_searchDebounceTimerId = SetTimer(
        g_hMainWnd,
        g_nextSearchDebounceTimerId,
        SEARCH_DEBOUNCE_MS,
        NULL);
}

LRESULT CALLBACK SearchSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                    UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
{
    (void)uIdSubclass;
    (void)dwRefData;

    if (msg == WM_SYSKEYDOWN && wParam == VK_LEFT && (GetKeyState(VK_MENU) & 0x8000)) {
        PostMessageW(g_hMainWnd, WM_INTLINK_BACK, 0, 0);
        return 0;
    }

    if (msg == WM_KEYDOWN && wParam == VK_RETURN) {
        CancelSearchDebounceTimer();
        TriggerSearchFromSearchBox(TRUE);
        return 0;
    }

    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

// 让左侧列表与当前内容区笔记保持一致：目标词条不在当前（过滤后的）列表时，
// 清除搜索与标签过滤回到完整列表，再选中并滚动到目标词条
static void SyncListToCurrentNote(void) {
    int targetId = g_currentNoteId;
    if (targetId == -1) return;

    int found = -1;
    int listCount = List_GetCount();
    for (int i = 0; i < listCount; i++) {
        if (List_GetItemId(i) == targetId) { found = i; break; }
    }

    if (found == -1) {
        CancelSearchDebounceTimer();
        SetWindowTextW(g_hSearch, L"");
        wcscpy(g_lastSearchKeyword, L"");
        InvalidateSearchSelection();
        UpdateTagFilterCombo();
        SendMessageW(g_hTagFilter, CB_SETCURSEL, 0, 0);
        RefreshNoteList(L"", L"所有笔记");
        listCount = List_GetCount();
        for (int i = 0; i < listCount; i++) {
            if (List_GetItemId(i) == targetId) { found = i; break; }
        }
    }

    if (found >= 0) {
        List_SetSelected(found);
        // 无论是否已可见，都把目标词条滚动到距顶部第 3 行的位置（上下文可见）
        int topWanted = found - 2;
        if (topWanted < 0) topWanted = 0;
        int curTop = ListView_GetTopIndex(g_hList);
        if (topWanted != curTop && curTop >= 0) {
            RECT rc;
            if (ListView_GetItemRect(g_hList, curTop, &rc, LVIR_BOUNDS)) {
                int rowH = (int)(rc.bottom - rc.top);
                if (rowH > 0) {
                    ListView_Scroll(g_hList, 0, (topWanted - curTop) * rowH);
                }
            }
        }
        ListView_EnsureVisible(g_hList, found, FALSE);
    }
}

// ========== HighlightSearchText ==========
void HighlightSearchText(void)
{
    int positions[MAX_MATCH_POSITIONS];
    int count;
    WCHAR keyword[SEARCH_KEYWORD_MAX];

    if (!g_hEdit || !g_hSearch) return;

    GetWindowTextW(g_hSearch, keyword, _countof(keyword));
    if (wcslen(keyword) == 0) {
        ClearSearchSelection(g_hEdit);
        UpdateStatusBar(L"就绪");
        return;
    }

    if (g_searchMode == 2) {
        ClearSearchSelection(g_hEdit);
        UpdateStatusBar(L"已按标题筛选");
        return;
    }

    count = CollectMatchesInCurrentNote(positions, _countof(positions));
    if (count <= 0) {
        ClearSearchSelection(g_hEdit);
        UpdateStatusBar(L"当前笔记中未找到匹配项");
        return;
    }

    SelectMatchByIndex(positions, count, 0);
}

// ==================== 跨笔记搜索导航 ====================
static int GetNoteIdFromList(int listIndex) {
    return List_GetItemId(listIndex);
}

static void NavigateTitleSearchResult(BOOL forward) {
    int listCount = List_GetCount();
    if (listCount <= 0) {
        UpdateStatusBar(L"没有匹配标题的笔记");
        return;
    }

    int currentIndex = List_GetSelectedIndex();
    int targetIndex;
    if (currentIndex < 0) {
        targetIndex = forward ? 0 : listCount - 1;
    } else if (forward) {
        targetIndex = (currentIndex + 1) % listCount;
    } else {
        targetIndex = (currentIndex + listCount - 1) % listCount;
    }

    int targetNoteId = GetNoteIdFromList(targetIndex);
    if (targetNoteId <= 0) {
        UpdateStatusBar(L"无法读取标题匹配结果");
        return;
    }

    ClearSearchSelection(g_hEdit);
    List_SetSelected(targetIndex);
    if (targetNoteId != g_currentNoteId) {
        LoadNoteContent(targetNoteId);
        if (g_currentNoteId != targetNoteId) return;
    }

    WCHAR noteTitle[512] = {0};
    List_GetItemText(targetIndex, noteTitle);

    WCHAR status[768];
    _snwprintf_s(status, _countof(status), _TRUNCATE,
                 L"标题匹配 %d/%d [%s]",
                 targetIndex + 1, listCount, noteTitle);
    UpdateStatusBar(status);
    SetFocus(g_hSearch);
}

void FindNextMatch(void) {
    WCHAR keyword[SEARCH_KEYWORD_MAX];
    GetWindowTextW(g_hSearch, keyword, _countof(keyword));
    int keywordLen = (int)wcslen(keyword);

    if (keywordLen == 0) {
        UpdateStatusBar(L"请先输入搜索关键词");
        return;
    }

    if (g_searchMode == 2) {
        NavigateTitleSearchResult(TRUE);
        return;
    }

    int listCount = (int)List_GetCount();
    if (listCount <= 0) {
        UpdateStatusBar(L"没有可搜索的笔记");
        return;
    }

    int currentListIdx = (int)List_GetSelectedIndex();
    if (currentListIdx == LB_ERR) currentListIdx = 0;

    int editPositions[MAX_MATCH_POSITIONS];
    int editMatchCount = CollectMatchesInCurrentNote(editPositions, MAX_MATCH_POSITIONS);

    int caretPos = GetCaretPosRich(g_hEdit);

    int nextEditIdx = -1;
    if (editMatchCount > 0) {
        for (int i = 0; i < editMatchCount; i++) {
            if (editPositions[i] > caretPos) {
                nextEditIdx = i;
                break;
            }
        }
    }

    if (nextEditIdx >= 0) {
        WCHAR status[128];
        swprintf(status, _countof(status), L"匹配 %d/%d (当前笔记)", nextEditIdx + 1, editMatchCount);
        UpdateStatusBar(status);

        SetSearchSelection(g_hEdit, editPositions[nextEditIdx],
                           editPositions[nextEditIdx] + keywordLen);
        SendMessageW(g_hEdit, EM_HIDESELECTION, FALSE, 0);
        return;
    }

    int nextListIdx = currentListIdx + 1;
    int searchedCount = 0;
    /* 循环里会真实切换笔记；耗尽后必须先回到原笔记，否则 editPositions
       是原笔记的坐标，却会在当前（已切换的）笔记里选区。 */
    const int origListIdx = currentListIdx;
    const int origNoteId = g_currentNoteId;

    while (searchedCount < listCount) {
        if (nextListIdx >= listCount) {
            nextListIdx = 0;
        }

        int nextNoteId = GetNoteIdFromList(nextListIdx);
        if (nextNoteId > 0 && nextNoteId != g_currentNoteId) {
            List_SetSelected(nextListIdx);
            LoadNoteContent(nextNoteId);
            if (g_currentNoteId != nextNoteId) return;

            int newPositions[MAX_MATCH_POSITIONS];
            int newMatchCount = CollectMatchesInCurrentNote(newPositions, MAX_MATCH_POSITIONS);

            if (newMatchCount > 0) {
                WCHAR noteTitle[512] = {0};
                int selIdx = (int)List_GetSelectedIndex();
                if (selIdx != LB_ERR) {
                    List_GetItemText(selIdx, noteTitle);
                }

                WCHAR status[256];
                _snwprintf_s(status, _countof(status), _TRUNCATE, L"匹配 1/%d [%s]", newMatchCount, noteTitle);
                UpdateStatusBar(status);

                SetSearchSelection(g_hEdit, newPositions[0],
                                   newPositions[0] + keywordLen);
                SendMessageW(g_hEdit, EM_HIDESELECTION, FALSE, 0);
                SetFocus(g_hSearch);
                return;
            }
        }

        nextListIdx++;
        searchedCount++;

        if (nextListIdx >= listCount) nextListIdx = 0;
        if (searchedCount >= listCount) break;
    }

    if (editMatchCount > 0) {
        if (origNoteId > 0 && g_currentNoteId != origNoteId) {
            List_SetSelected(origListIdx);
            LoadNoteContent(origNoteId);
        }
        SetSearchSelection(g_hEdit, editPositions[0],
                           editPositions[0] + keywordLen);
        SendMessageW(g_hEdit, EM_HIDESELECTION, FALSE, 0);
        UpdateStatusBar(L"已到达最后一个匹配，返回第一个");
    } else {
        if (origNoteId > 0 && g_currentNoteId != origNoteId) {
            List_SetSelected(origListIdx);
            LoadNoteContent(origNoteId);
        }
        UpdateStatusBar(L"未找到匹配项");
    }
}

void FindPrevMatch(void) {
    WCHAR keyword[SEARCH_KEYWORD_MAX];
    GetWindowTextW(g_hSearch, keyword, _countof(keyword));
    int keywordLen = (int)wcslen(keyword);

    if (keywordLen == 0) {
        UpdateStatusBar(L"请先输入搜索关键词");
        return;
    }

    if (g_searchMode == 2) {
        NavigateTitleSearchResult(FALSE);
        return;
    }

    int listCount = (int)List_GetCount();
    if (listCount <= 0) {
        UpdateStatusBar(L"没有可搜索的笔记");
        return;
    }

    int currentListIdx = (int)List_GetSelectedIndex();
    if (currentListIdx == LB_ERR) currentListIdx = 0;

    int editPositions[MAX_MATCH_POSITIONS];
    int editMatchCount = CollectMatchesInCurrentNote(editPositions, MAX_MATCH_POSITIONS);

    int caretPos = GetCaretPosRich(g_hEdit);

    int prevEditIdx = -1;
    if (editMatchCount > 0) {
        for (int i = editMatchCount - 1; i >= 0; i--) {
            if (editPositions[i] < caretPos) {
                prevEditIdx = i;
                break;
            }
        }
    }

    if (prevEditIdx >= 0) {
        WCHAR status[128];
        swprintf(status, _countof(status), L"匹配 %d/%d", prevEditIdx + 1, editMatchCount);
        UpdateStatusBar(status);

        SetSearchSelection(g_hEdit, editPositions[prevEditIdx],
                           editPositions[prevEditIdx] + keywordLen);
        SendMessageW(g_hEdit, EM_HIDESELECTION, FALSE, 0);
        return;
    }

    int prevListIdx = currentListIdx - 1;
    int searchedCount = 0;
    /* 同 FindNextMatch：耗尽后先回原笔记再走收尾分支 */
    const int origListIdx = currentListIdx;
    const int origNoteId = g_currentNoteId;

    while (searchedCount < listCount) {
        if (prevListIdx < 0) {
            prevListIdx = listCount - 1;
        }

        int prevNoteId = GetNoteIdFromList(prevListIdx);
        if (prevNoteId > 0 && prevNoteId != g_currentNoteId) {
            List_SetSelected(prevListIdx);
            LoadNoteContent(prevNoteId);
            if (g_currentNoteId != prevNoteId) return;

            int newPositions[MAX_MATCH_POSITIONS];
            int newMatchCount = CollectMatchesInCurrentNote(newPositions, MAX_MATCH_POSITIONS);

            if (newMatchCount > 0) {
                WCHAR noteTitle[512] = {0};
                int selIdx = (int)List_GetSelectedIndex();
                if (selIdx != LB_ERR) {
                    List_GetItemText(selIdx, noteTitle);
                }

                WCHAR status[256];
                _snwprintf_s(status, _countof(status), _TRUNCATE, L"匹配 %d/%d (最后) [%s]", newMatchCount, newMatchCount, noteTitle);
                UpdateStatusBar(status);

                int lastIdx = newMatchCount - 1;
                SetSearchSelection(g_hEdit, newPositions[lastIdx],
                                   newPositions[lastIdx] + keywordLen);
                SendMessageW(g_hEdit, EM_HIDESELECTION, FALSE, 0);
                SetFocus(g_hSearch);
                return;
            }
        }

        prevListIdx--;
        searchedCount++;

        if (searchedCount >= listCount) break;
    }

    if (editMatchCount > 0) {
        if (origNoteId > 0 && g_currentNoteId != origNoteId) {
            List_SetSelected(origListIdx);
            LoadNoteContent(origNoteId);
        }
        int lastIdx = editMatchCount - 1;
        SetSearchSelection(g_hEdit, editPositions[lastIdx],
                           editPositions[lastIdx] + keywordLen);
        SendMessageW(g_hEdit, EM_HIDESELECTION, FALSE, 0);
        UpdateStatusBar(L"已到达第一个匹配，返回最后一个");
    } else {
        if (origNoteId > 0 && g_currentNoteId != origNoteId) {
            List_SetSelected(origListIdx);
            LoadNoteContent(origNoteId);
        }
        UpdateStatusBar(L"未找到匹配项");
    }
}
void RestoreSearchBoxFocus(BOOL keepFocus, DWORD selStart, DWORD selEnd)
{
    SendMessageW(g_hEdit, EM_HIDESELECTION, FALSE, 0);

    if (keepFocus)
    {
        SetFocus(g_hSearch);
        SendMessageW(g_hSearch, EM_SETSEL, selStart, selEnd);
    }
}

static BOOL IsCurrentNoteEncrypted(void) {
    if (!g_db || g_currentNoteId < 0) return FALSE;

    sqlite3_stmt *stmt = NULL;
    BOOL encrypted = FALSE;
    if (sqlite3_prepare_v2(
            g_db, "SELECT encrypted FROM notes WHERE id = ?;",
            -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, g_currentNoteId);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            encrypted = sqlite3_column_int(stmt, 0) != 0;
        }
        sqlite3_finalize(stmt);
    }
    return encrypted;
}

/* ==================== 搜索命中过滤：跳过 RichEdit 隐藏域指令 ====================
   附件链接与内部链接都以 RTF HYPERLINK 域存储。RichEdit 的内部文本里同时存在两段：
     · 隐藏域指令  HYPERLINK "snowlite://file/文件名"   （不显示，但参与查找）
     · 可见显示文字  文件名                              （蓝色下划线）
   EM_FINDTEXTW 会在隐藏域指令里也命中，而 EM_EXSETSEL 选中隐藏区间时会被 RichEdit
   强制改写成整条域（实测请求 [46,50] → 实际 [18,71]），造成两个后果：
     1) 关键词看起来"没有变颜色"（选中的是看不见的域代码，或整条域被选中）；
     2) FindNext/FindPrev 的游标取选区起点，被拉回域起点后在同一个隐藏命中上原地打转，
        永远走不到可见文字，也走不到后面的表格。
   因此这里把与隐藏域指令区间有重叠的命中剔除，只保留可见文字（正文、链接显示文字、
   表格单元格）的命中。文档里没有域指令时走快速预检，不读全文。 */

#define SEARCH_HIDDEN_SCAN_MAX 4000000   /* 超过该长度的笔记不做过滤，退回旧行为 */

typedef struct {
    int start;   /* 域指令起点（HYPERLINK 的 H） */
    int end;     /* 域指令终点（闭合引号之后，exclusive） */
} HiddenFieldRange;

/* 收集文档中所有 HYPERLINK 域指令区间。返回区间个数，*outRanges 由调用方 free。
   读全文失败或超大文档时返回 0（调用方退回旧行为，不会更糟）。 */
static int CollectHiddenFieldRanges(HWND hEdit, HiddenFieldRange **outRanges)
{
    static const WCHAR marker[] = L"HYPERLINK \"";
    const int markerLen = 11;   /* 含开引号 */
    HiddenFieldRange *ranges = NULL;
    int count = 0;
    int cap = 0;
    int textLen;
    int copied;
    WCHAR *all = NULL;
    TEXTRANGEW tr;
    FINDTEXTW pre;

    if (outRanges) *outRanges = NULL;
    if (!hEdit || !outRanges) return 0;

    textLen = GetRichEditTextLength(hEdit);
    if (textLen <= 0 || textLen > SEARCH_HIDDEN_SCAN_MAX) return 0;

    /* 快速预检：文档里没有域指令就不必读全文（绝大多数笔记走这条路） */
    ZeroMemory(&pre, sizeof(pre));
    pre.chrg.cpMin = 0;
    pre.chrg.cpMax = textLen;
    pre.lpstrText = (LPWSTR)marker;
    if (SendMessageW(hEdit, EM_FINDTEXTW, FR_DOWN, (LPARAM)&pre) == -1) return 0;

    all = (WCHAR*)malloc(((size_t)textLen + 1) * sizeof(WCHAR));
    if (!all) return 0;

    ZeroMemory(&tr, sizeof(tr));
    tr.chrg.cpMin = 0;
    tr.chrg.cpMax = textLen;
    tr.lpstrText = all;
    copied = (int)SendMessageW(hEdit, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
    if (copied < 0) copied = 0;
    if (copied > textLen) copied = textLen;
    all[copied] = 0;

    for (int i = 0; i + markerLen <= copied; ) {
        if (wcsncmp(all + i, marker, markerLen) != 0) { i++; continue; }
        /* 只把本程序生成的 snowlite:// 域指令当作隐藏区；
           正文里字面写出的 HYPERLINK "关键词" 是可见内容，不能过滤掉 */
        if (wcsncmp(all + i + markerLen, L"snowlite://", 11) != 0) {
            i = i + markerLen;
            continue;
        }

        int j = i + markerLen;
        while (j < copied && all[j] != L'"') j++;
        int end = (j < copied) ? (j + 1) : copied;

        if (count >= cap) {
            if (cap > INT_MAX / 2 / (int)sizeof(HiddenFieldRange)) {
                free(all);
                free(ranges);
                return 0;
            }
            int newCap = cap ? cap * 2 : 16;
            HiddenFieldRange *nr = (HiddenFieldRange*)realloc(ranges,
                                        (size_t)newCap * sizeof(HiddenFieldRange));
            if (!nr) {   /* 分配失败：放弃过滤，退回旧行为 */
                free(all);
                free(ranges);
                return 0;
            }
            ranges = nr;
            cap = newCap;
        }
        ranges[count].start = i;
        ranges[count].end = end;
        count++;
        i = end;   /* 域指令内的引号不再重复扫描 */
    }

    free(all);
    if (count == 0) {
        free(ranges);
        return 0;
    }
    *outRanges = ranges;
    return count;
}

static BOOL HitOverlapsHiddenRange(int start, int end,
                                   const HiddenFieldRange *ranges, int count)
{
    for (int i = 0; i < count; i++) {
        if (start < ranges[i].end && end > ranges[i].start) return TRUE;
    }
    return FALSE;
}

int CollectMatchesInCurrentNote(int *positions, int maxCount)
{
    WCHAR keyword[SEARCH_KEYWORD_MAX];
    int keywordLen;
    int textLen;
    int count = 0;
    FINDTEXTW ft;
    LRESULT pos;
    HiddenFieldRange *hidden = NULL;
    int hiddenCount = 0;

    if (!positions || maxCount <= 0 || !g_hEdit) return 0;
    if (IsCurrentNoteEncrypted()) return 0;

    GetWindowTextW(g_hSearch, keyword, _countof(keyword));
    keywordLen = (int)wcslen(keyword);
    if (keywordLen == 0) return 0;

    if (g_searchMode == 2) return 0;

    textLen = GetRichEditTextLength(g_hEdit);
    hiddenCount = CollectHiddenFieldRanges(g_hEdit, &hidden);

    ZeroMemory(&ft, sizeof(ft));
    ft.chrg.cpMin = 0;
    ft.chrg.cpMax = textLen;
    ft.lpstrText = keyword;

    DWORD flags = FR_DOWN;
    if (g_searchMode == 1) {
        flags |= FR_MATCHCASE;
    }

    while ((pos = SendMessageW(g_hEdit, EM_FINDTEXTW, flags, (LPARAM)&ft)) != -1) {
        int hitStart = (int)pos;
        int hitEnd = hitStart + keywordLen;

        if (hiddenCount > 0 && HitOverlapsHiddenRange(hitStart, hitEnd, hidden, hiddenCount)) {
            /* 命中落在隐藏域指令里：丢弃，并用 +1 继续找，避免漏掉紧邻的可见命中 */
            if (hitStart + 1 > textLen) break;
            ft.chrg.cpMin = hitStart + 1;
            ft.chrg.cpMax = textLen;
            continue;
        }

        positions[count++] = hitStart;
        if (count >= maxCount) break;

        ft.chrg.cpMin = hitStart + max(1, keywordLen);
        ft.chrg.cpMax = textLen;
    }

    free(hidden);
    return count;
}

void SelectMatchByIndex(int *positions, int count, int index)
{
    WCHAR keyword[SEARCH_KEYWORD_MAX];
    WCHAR status[128];
    int keywordLen;
    LONG startPos;
    LONG endPos;

    if (!positions || count <= 0 || index < 0 || index >= count) return;

    GetWindowTextW(g_hSearch, keyword, _countof(keyword));
    keywordLen = (int)wcslen(keyword);
    if (keywordLen <= 0) return;

    startPos = positions[index];
    endPos = startPos + keywordLen;

    SetSearchSelection(g_hEdit, startPos, endPos);
    SendMessageW(g_hEdit, EM_SCROLLCARET, 0, 0);
    SendMessageW(g_hEdit, EM_HIDESELECTION, FALSE, 0);

    swprintf(status, _countof(status), L"找到 %d 处匹配 (第%d个)", count, index + 1);
    UpdateStatusBar(status);
}

void TriggerSearchFromSearchBox(BOOL keepFocus)
{
    WCHAR keyword[SEARCH_KEYWORD_MAX];
    WCHAR tagFilter[128] = L"";
    int listCount;
    int firstId;
    DWORD selStart = 0;
    DWORD selEnd = 0;

    if (!g_hSearch) return;

    SendMessageW(g_hSearch, EM_GETSEL, (WPARAM)&selStart, (LPARAM)&selEnd);
    GetWindowTextW(g_hSearch, keyword, _countof(keyword));

    if (g_hTagFilter) {
        GetWindowTextW(g_hTagFilter, tagFilter, _countof(tagFilter));
    }

    ClearSearchSelection(g_hEdit);
    wcscpy_s(g_lastSearchKeyword, _countof(g_lastSearchKeyword), keyword);

    RefreshNoteList(keyword, tagFilter);

    if (wcslen(keyword) == 0) {
        UpdateStatusBar(L"就绪");
        RestoreSearchBoxFocus(keepFocus, selStart, selEnd);
        return;
    }

    listCount = (int)List_GetCount();
    if (listCount <= 0) {
        UpdateStatusBar(L"未找到包含关键词的笔记");
        RestoreSearchBoxFocus(keepFocus, selStart, selEnd);
        return;
    }

    List_SetSelected(0);
    firstId = List_GetItemId(0);

    if (firstId != LB_ERR && firstId != g_currentNoteId) {
        LoadNoteContent(firstId);
    }

    HighlightSearchText();
    RestoreSearchBoxFocus(keepFocus, selStart, selEnd);
}

// ==================== 数据库相关函数 ====================
void EnsureTables(sqlite3 *db) {
    sqlite3_exec(db, "PRAGMA foreign_keys = ON;", NULL, NULL, NULL);

    const char *sqlNotes = "CREATE TABLE IF NOT EXISTS notes ("
                           "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                           "title TEXT NOT NULL,"
                           "content TEXT,"
                           "created DATETIME DEFAULT CURRENT_TIMESTAMP,"
                           "modified DATETIME DEFAULT CURRENT_TIMESTAMP);";
    
    char *errmsg = NULL;
    int rc = sqlite3_exec(db, sqlNotes, NULL, NULL, &errmsg);
    if (rc != SQLITE_OK) {
        WCHAR errMsg[512] = {0};
        if (errmsg) UTF8ToWide(errmsg, errMsg, 512);
        else wcscpy_s(errMsg, _countof(errMsg), L"未知数据库错误");
        ShowMessage(NULL, errMsg, L"数据库错误", MB_ICONERROR);
        sqlite3_free(errmsg);
    }

    const char *sqlTags = "CREATE TABLE IF NOT EXISTS tags ("
                          "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                          "name TEXT UNIQUE NOT NULL);";
    rc = sqlite3_exec(db, sqlTags, NULL, NULL, &errmsg);
    if (rc != SQLITE_OK) {
        WCHAR errMsg[512] = {0};
        if (errmsg) UTF8ToWide(errmsg, errMsg, 512);
        else wcscpy_s(errMsg, _countof(errMsg), L"未知数据库错误");
        ShowMessage(NULL, errMsg, L"数据库错误", MB_ICONERROR);
        sqlite3_free(errmsg);
    }

    const char *sqlNoteTags = "CREATE TABLE IF NOT EXISTS note_tags ("
                              "note_id INTEGER,"
                              "tag_id INTEGER,"
                              "PRIMARY KEY (note_id, tag_id),"
                              "FOREIGN KEY (note_id) REFERENCES notes(id) ON DELETE CASCADE,"
                              "FOREIGN KEY (tag_id) REFERENCES tags(id) ON DELETE CASCADE);";
    rc = sqlite3_exec(db, sqlNoteTags, NULL, NULL, &errmsg);
    if (rc != SQLITE_OK) {
        WCHAR errMsg[512] = {0};
        if (errmsg) UTF8ToWide(errmsg, errMsg, 512);
        else wcscpy_s(errMsg, _countof(errMsg), L"未知数据库错误");
        ShowMessage(NULL, errMsg, L"数据库错误", MB_ICONERROR);
        sqlite3_free(errmsg);
    }
    
    sqlite3_exec(db, "CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value TEXT);", NULL, NULL, NULL);

    int userVersion = 0;
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, "PRAGMA user_version;", -1, &stmt, NULL) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) userVersion = sqlite3_column_int(stmt, 0);
        sqlite3_finalize(stmt);
    }

    if (userVersion < SCHEMA_VERSION) {
        if (userVersion < 1) {
            sqlite3_exec(db, "ALTER TABLE notes ADD COLUMN marked INTEGER DEFAULT 0;", NULL, NULL, NULL);
            sqlite3_exec(db, "ALTER TABLE notes ADD COLUMN encrypted INTEGER DEFAULT 0;", NULL, NULL, NULL);
            sqlite3_exec(db, "ALTER TABLE notes ADD COLUMN password_hash BLOB;", NULL, NULL, NULL);
            sqlite3_exec(db, "ALTER TABLE notes ADD COLUMN read_only INTEGER DEFAULT 0;", NULL, NULL, NULL);
            sqlite3_exec(db, "ALTER TABLE notes ADD COLUMN plain_text TEXT;", NULL, NULL, NULL);
        }
        char pragmaBuf[64];
        snprintf(pragmaBuf, sizeof(pragmaBuf), "PRAGMA user_version = %d;", SCHEMA_VERSION);
        sqlite3_exec(db, pragmaBuf, NULL, NULL, NULL);
    }
    
    sqlite3_exec(db, "CREATE INDEX IF NOT EXISTS idx_notes_sort ON notes(marked DESC, id DESC);", NULL, NULL, NULL);
    sqlite3_exec(db, "CREATE INDEX IF NOT EXISTS idx_notes_title ON notes(title);", NULL, NULL, NULL);

    /* FTS5 全文搜索索引（trigram 分词器支持子串匹配） */
    {
        int ftsExists = 0;
        sqlite3_stmt *ftsCheck = NULL;
        if (sqlite3_prepare_v2(db, "SELECT name FROM sqlite_master WHERE type='table' AND name='notes_fts';", -1, &ftsCheck, NULL) == SQLITE_OK) {
            if (sqlite3_step(ftsCheck) == SQLITE_ROW) ftsExists = 1;
            sqlite3_finalize(ftsCheck);
        }
        if (sqlite3_exec(db,
            "CREATE VIRTUAL TABLE IF NOT EXISTS notes_fts USING fts5("
            "title, plain_text, content='notes', content_rowid='id', tokenize='trigram');",
            NULL, NULL, NULL) == SQLITE_OK) {
            sqlite3_exec(db,
                "CREATE TRIGGER IF NOT EXISTS notes_ai AFTER INSERT ON notes BEGIN "
                "INSERT INTO notes_fts(rowid, title, plain_text) VALUES (new.id, new.title, new.plain_text); END;",
                NULL, NULL, NULL);
            sqlite3_exec(db,
                "CREATE TRIGGER IF NOT EXISTS notes_ad AFTER DELETE ON notes BEGIN "
                "INSERT INTO notes_fts(notes_fts, rowid, title, plain_text) VALUES('delete', old.id, old.title, old.plain_text); END;",
                NULL, NULL, NULL);
            sqlite3_exec(db,
                "CREATE TRIGGER IF NOT EXISTS notes_au AFTER UPDATE ON notes BEGIN "
                "INSERT INTO notes_fts(notes_fts, rowid, title, plain_text) VALUES('delete', old.id, old.title, old.plain_text); "
                "INSERT INTO notes_fts(rowid, title, plain_text) VALUES (new.id, new.title, new.plain_text); END;",
                NULL, NULL, NULL);
            if (!ftsExists) {
                sqlite3_exec(db, "INSERT INTO notes_fts(notes_fts) VALUES('rebuild');", NULL, NULL, NULL);
            }
            g_fts5Available = TRUE;
        } else {
            g_fts5Available = FALSE;
        }
    }
}

BOOL GenerateDbFilename(WCHAR *filename, int maxLen) {
    if (!filename || maxLen <= 0) return FALSE;
    filename[0] = 0;

    SYSTEMTIME st;
    GetLocalTime(&st);

    for (int attempt = 0; attempt < 128; attempt++) {
        DWORD randomValue = 0;
        if (!BCRYPT_SUCCESS(BCryptGenRandom(
                NULL, (PUCHAR)&randomValue, sizeof(randomValue),
                BCRYPT_USE_SYSTEM_PREFERRED_RNG))) {
            return FALSE;
        }

        int nameLen = _snwprintf_s(
            filename, (size_t)maxLen, _TRUNCATE,
            L"db_%04d%02d%02d_%02d%02d%02d_%08lx.db",
            st.wYear, st.wMonth, st.wDay,
            st.wHour, st.wMinute, st.wSecond,
            (unsigned long)randomValue);
        if (nameLen < 0) return FALSE;

        WCHAR fullPath[MAX_PATH * 2];
        int pathLen = _snwprintf_s(
            fullPath, _countof(fullPath), _TRUNCATE,
            L"%s\\%s", g_databasesDir, filename);
        if (pathLen < 0) return FALSE;
        if (GetFileAttributesW(fullPath) == INVALID_FILE_ATTRIBUTES) {
            DWORD error = GetLastError();
            if (error == ERROR_FILE_NOT_FOUND ||
                error == ERROR_PATH_NOT_FOUND) {
                return TRUE;
            }
        }
    }

    filename[0] = 0;
    return FALSE;
}

void WriteDatabaseAlias(const WCHAR *dbPath, const WCHAR *alias) {
    sqlite3 *db = NULL;
    if (sqlite3_open16(dbPath, &db) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return;
    }
    sqlite3_busy_timeout(db, 5000);
    sqlite3_exec(db, "CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value TEXT);", NULL, NULL, NULL);
    char *aliasUTF8 = WideToUTF8(alias);
    const char *sql = "INSERT OR REPLACE INTO meta (key, value) VALUES ('alias', ?);";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, aliasUTF8, -1, SQLITE_TRANSIENT); 
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
    free(aliasUTF8);
    sqlite3_close(db);
}

BOOL ReadDatabaseAlias(const WCHAR *dbPath, WCHAR *alias, int aliasLen) {
    BOOL found = FALSE;
    
    if (!dbPath || !alias || aliasLen <= 0) return FALSE;
    alias[0] = L'\0';

    if (g_db && _wcsicmp(dbPath, g_currentDbPath) == 0) {
        const char *sql = "SELECT value FROM meta WHERE key = 'alias';";
        sqlite3_stmt *stmt = NULL;
        if (sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL) == SQLITE_OK) {
            if (sqlite3_step(stmt) == SQLITE_ROW) {
                const char *value = (const char*)sqlite3_column_text(stmt, 0);
                if (value && value[0]) {
                    UTF8ToWide(value, alias, aliasLen);
                    found = TRUE;
                }
            }
            sqlite3_finalize(stmt);
        }
    }
    
    if (!found) {
        sqlite3 *db = NULL;
        if (sqlite3_open16(dbPath, &db) == SQLITE_OK) {
            sqlite3_busy_timeout(db, 5000);
            sqlite3_exec(db, "CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value TEXT);", NULL, NULL, NULL);
            const char *sql = "SELECT value FROM meta WHERE key = 'alias';";
            sqlite3_stmt *stmt = NULL;
            if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
                if (sqlite3_step(stmt) == SQLITE_ROW) {
                    const char *value = (const char*)sqlite3_column_text(stmt, 0);
                    if (value && value[0]) {
                        UTF8ToWide(value, alias, aliasLen);
                        found = TRUE;
                    }
                }
                sqlite3_finalize(stmt);
            }
            sqlite3_close(db);
        } else {
            if (db) sqlite3_close(db);
        }
    }
    
    if (!found) {
        const WCHAR *name = wcsrchr(dbPath, L'\\');
        name = name ? name + 1 : dbPath;
        wcsncpy(alias, name, aliasLen - 1);
        alias[aliasLen - 1] = 0;
        WCHAR *dot = wcsrchr(alias, L'.');
        if (dot) *dot = 0;
    }
    return TRUE;
}

static void FreeDbSelectItemData(void) {
    if (!g_hDbSelect || !IsWindow(g_hDbSelect)) return;
    int count = SendMessage(g_hDbSelect, CB_GETCOUNT, 0, 0);
    for (int i = 0; i < count; i++) {
        LRESULT data = SendMessage(g_hDbSelect, CB_GETITEMDATA, i, 0);
        if (data != CB_ERR && data != 0) {
            free((WCHAR*)data);
            SendMessage(g_hDbSelect, CB_SETITEMDATA, i, 0);
        }
    }
}

void UpdateDbSelectCombo(void) {
    if (!g_hDbSelect || !g_databasesDir[0]) return;

    FreeDbSelectItemData();
    SendMessage(g_hDbSelect, CB_RESETCONTENT, 0, 0);    
  
    CreateDirectoryW(g_databasesDir, NULL);
    
    WCHAR searchPath[MAX_PATH * 2];
    swprintf_s(searchPath, _countof(searchPath), L"%s\\*.db", g_databasesDir);
    
    WIN32_FIND_DATAW findData;
    HANDLE hFind = FindFirstFileW(searchPath, &findData);
    int currentIdx = -1;
    int idx = 0;
    int failedCount = 0;
    
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                continue;
            }
            
            WCHAR fullPath[MAX_PATH * 2];
            swprintf_s(fullPath, _countof(fullPath), L"%s\\%s", g_databasesDir, findData.cFileName);
            WCHAR alias[128];
            ReadDatabaseAlias(fullPath, alias, 128);
            
            if (alias[0] == 0) {
                wcsncpy(alias, findData.cFileName, _countof(alias) - 1);
                alias[_countof(alias) - 1] = 0;
                WCHAR *dot = wcsrchr(alias, L'.');
                if (dot) *dot = 0;
            }
            
            int itemIdx = SendMessageW(g_hDbSelect, CB_ADDSTRING, 0, (LPARAM)alias);
            
            if (itemIdx == CB_ERR || itemIdx == CB_ERRSPACE) {
                failedCount++;
                continue;
            }
            
            WCHAR *filename = (WCHAR*)malloc((wcslen(findData.cFileName) + 1) * sizeof(WCHAR));
            if (filename) {
                wcscpy_s(filename, wcslen(findData.cFileName) + 1, findData.cFileName);
                if (SendMessage(g_hDbSelect, CB_SETITEMDATA, itemIdx,
                                (LPARAM)filename) == CB_ERR) {
                    free(filename);
                    SendMessage(g_hDbSelect, CB_DELETESTRING, itemIdx, 0);
                    failedCount++;
                    continue;
                }
            } else {
                SendMessage(g_hDbSelect, CB_DELETESTRING, itemIdx, 0);
                failedCount++;
                continue;
            }
            
            if (_wcsicmp(fullPath, g_currentDbPath) == 0) {
                currentIdx = itemIdx;
            }
            idx++;
        } while (FindNextFileW(hFind, &findData));
        FindClose(hFind);
    }
    
    if (currentIdx == -1 && g_db && g_currentDbPath[0]) {
        // 当前打开的数据库不在 databases 目录内：追加“外部”条目，避免下拉框误选第一项
        const WCHAR *fileNameOnly = wcsrchr(g_currentDbPath, L'\\');
        fileNameOnly = fileNameOnly ? fileNameOnly + 1 : g_currentDbPath;
        WCHAR alias[128];
        ReadDatabaseAlias(g_currentDbPath, alias, _countof(alias));
        if (!alias[0]) {
            wcsncpy(alias, fileNameOnly, _countof(alias) - 1);
            alias[_countof(alias) - 1] = 0;
        }
        WCHAR text[160];
        _snwprintf_s(text, _countof(text), _TRUNCATE, L"%s（外部）", alias);
        int itemIdx = SendMessageW(g_hDbSelect, CB_ADDSTRING, 0, (LPARAM)text);
        if (itemIdx != CB_ERR && itemIdx != CB_ERRSPACE) {
            WCHAR *fullPath = (WCHAR*)malloc((wcslen(g_currentDbPath) + 1) * sizeof(WCHAR));
            if (fullPath) {
                wcscpy_s(fullPath, wcslen(g_currentDbPath) + 1, g_currentDbPath);
                if (SendMessage(g_hDbSelect, CB_SETITEMDATA, itemIdx,
                                (LPARAM)fullPath) != CB_ERR) {
                    currentIdx = itemIdx;
                } else {
                    free(fullPath);
                    SendMessage(g_hDbSelect, CB_DELETESTRING, itemIdx, 0);
                }
            } else {
                SendMessage(g_hDbSelect, CB_DELETESTRING, itemIdx, 0);
            }
        }
    }

    if (idx == 0 && currentIdx == -1) {
        int placeholderIdx = SendMessageW(g_hDbSelect, CB_ADDSTRING, 0, (LPARAM)L"默认库");
        if (placeholderIdx != CB_ERR && placeholderIdx != CB_ERRSPACE) {
            SendMessage(g_hDbSelect, CB_SETCURSEL, placeholderIdx, 0);
            SendMessage(g_hDbSelect, CB_SETITEMDATA, placeholderIdx, 0);
        }
    } else {
        if (currentIdx != -1 && currentIdx < SendMessage(g_hDbSelect, CB_GETCOUNT, 0, 0)) {
            SendMessage(g_hDbSelect, CB_SETCURSEL, currentIdx, 0);
        } else {
            SendMessage(g_hDbSelect, CB_SETCURSEL, 0, 0);
        }
    }
    
    if (failedCount > 0) {
        WCHAR warnMsg[256];
        swprintf_s(warnMsg, _countof(warnMsg), L"有 %d 个数据库文件加载失败", failedCount);
        UpdateStatusBar(warnMsg);
    }
}

static void DeleteNewDatabaseFiles(const WCHAR *dbPath) {
    if (!dbPath || !*dbPath) return;
    DeleteFileW(dbPath);
    WCHAR sidePath[MAX_PATH * 2];
    if (_snwprintf_s(sidePath, _countof(sidePath), _TRUNCATE, L"%s-wal", dbPath) > 0) {
        DeleteFileW(sidePath);
    }
    if (_snwprintf_s(sidePath, _countof(sidePath), _TRUNCATE, L"%s-shm", dbPath) > 0) {
        DeleteFileW(sidePath);
    }
}

BOOL OpenOrCreateDatabase(const WCHAR *dbPath) {
    if (!dbPath || !*dbPath ||
        wcslen(dbPath) >= _countof(g_currentDbPath)) {
        MessageBoxW(g_hMainWnd, L"数据库路径无效或过长。",
                    L"错误", MB_ICONERROR);
        return FALSE;
    }
    if (g_db && _wcsicmp(dbPath, g_currentDbPath) == 0) {
        UpdateDbSelectCombo();
        return TRUE;
    }

    if (g_currentNoteId != -1) {
        if (!EnsureCurrentNoteSaved(g_hMainWnd)) {
            UpdateDbSelectCombo();
            return FALSE;
        }
    }

    BOOL fileExisted = (GetFileAttributesW(dbPath) != INVALID_FILE_ATTRIBUTES);

    sqlite3 *newDb = NULL;
    int rc = sqlite3_open16(dbPath, &newDb);
    if (rc != SQLITE_OK) {
        WCHAR msg[512];
        swprintf_s(msg, _countof(msg),
                   L"无法打开数据库文件：\n%s\n\n请检查文件是否损坏或权限不足。",
                   dbPath);
        MessageBoxW(g_hMainWnd ? g_hMainWnd : NULL, msg, L"错误", MB_ICONERROR);
        if (newDb) sqlite3_close(newDb);
        if (!fileExisted) DeleteNewDatabaseFiles(dbPath);
        UpdateDbSelectCombo();
        return FALSE;
    }

    sqlite3_busy_timeout(newDb, 5000);
    BOOL newCompatMode = FALSE;
    sqlite3_stmt *walStmt = NULL;
    BOOL walEnabled = FALSE;
    if (sqlite3_prepare_v2(newDb, "PRAGMA journal_mode=WAL;",
                           -1, &walStmt, NULL) == SQLITE_OK) {
        if (sqlite3_step(walStmt) == SQLITE_ROW) {
            const char *mode = (const char*)sqlite3_column_text(walStmt, 0);
            walEnabled = mode && _stricmp(mode, "wal") == 0;
        }
        sqlite3_finalize(walStmt);
    }
    if (!walEnabled) {
        /* WAL 尽力而为：目录不可写/文件被占用/杀软锁定时启用会失败，
           不能因此拒绝打开整个库 —— 降级 journal_mode=DELETE 继续用。 */
        sqlite3_exec(newDb, "PRAGMA journal_mode=DELETE;", NULL, NULL, NULL);
        newCompatMode = TRUE;
    }

    EnsureTables(newDb);
    sqlite3_stmt *schemaStmt = NULL;
    rc = sqlite3_prepare_v2(
        newDb,
        "SELECT id, title, content, marked, encrypted, password_hash, "
        "read_only, plain_text FROM notes LIMIT 0;",
        -1, &schemaStmt, NULL);
    if (rc != SQLITE_OK) {
        if (schemaStmt) sqlite3_finalize(schemaStmt);
        sqlite3_close(newDb);
        MessageBoxW(g_hMainWnd,
                    L"数据库结构无效或无法初始化，已取消切换。",
                    L"数据库错误", MB_ICONERROR);
        if (!fileExisted) DeleteNewDatabaseFiles(dbPath);
        UpdateDbSelectCombo();
        return FALSE;
    }
    sqlite3_finalize(schemaStmt);

    /* 切库前先停掉可能仍在回填旧库的后台线程：递增代际让旧线程立即自行退出，
       再 signal 并等待；无论是否超时都关闭旧事件，避免跨库复用已 signaled 事件
       导致新库回填线程第一行就退出。 */
    InterlockedIncrement(&g_dbGeneration);
    if (g_hBackfillStopEvent) {
        InterlockedIncrement(&g_backfillGeneration);
        SetEvent(g_hBackfillStopEvent);
        ReapBackfillThreads(TRUE);
        CloseHandle(g_hBackfillStopEvent);
        g_hBackfillStopEvent = NULL;
    }

    sqlite3 *oldDb = g_db;
    g_db = newDb;
    g_dbCompatMode = newCompatMode;
    wcscpy_s(g_currentDbPath, _countof(g_currentDbPath), dbPath);
    if (oldDb) {
        /* 切库前把 WAL 落盘，否则 -wal 滞留数据、外部拷贝 db 主文件丢内容 */
        sqlite3_exec(oldDb, "PRAGMA wal_checkpoint(TRUNCATE);", NULL, NULL, NULL);
        sqlite3_close(oldDb);
    }

    BackfillPlainTextIndex(g_db);

    const char *checkAliasSql = "SELECT value FROM meta WHERE key = 'alias';";
    sqlite3_stmt *stmt = NULL;
    BOOL hasAlias = FALSE;
    if (sqlite3_prepare_v2(g_db, checkAliasSql, -1, &stmt, NULL) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            hasAlias = TRUE;
        }
        sqlite3_finalize(stmt);
    }
    if (!hasAlias) {
        WriteDatabaseAlias(dbPath, L"默认库");
    }
    
    g_savedSelectedNoteId = -1;
    g_savedTopIndex = 0;
    g_currentNoteId = -1;
    g_currentNoteTitle[0] = 0;
    g_noteDirty = FALSE;
    g_editBoundNoteId = -1;   /* 切库：编辑区暂存旧库内容，随即被重载 */
    /* 内部链接后退历史是旧库的 noteId，必须清零，否则 Alt+← 会加载新库同 ID 的别的笔记 */
    g_intLinkHistoryCount = 0;
    g_intLinkTarget[0] = 0;
    g_intLinkOpenTitle[0] = 0;
    g_intLinkConfirmed = FALSE;
    InvalidateSearchSelection();

    /* 切库后编辑区仍是旧库内容，撤销待触发的方括号重着色：
       否则定时器会在新库上按旧标题查库，做一次无意义着色。 */
    if (g_hMainWnd) KillTimer(g_hMainWnd, IDT_BRACKET_RECOLOR);

    CancelSearchDebounceTimer();
    SetWindowTextW(g_hSearch, L"");
    wcscpy(g_lastSearchKeyword, L"");
    CancelSearchDebounceTimer();

    UpdateTagFilterCombo();
    SendMessage(g_hTagFilter, CB_SETCURSEL, 0, 0);

    RefreshNoteList(L"", L"所有笔记");
    
    int count = List_GetCount();
    if (count > 0) {
        List_SetSelected(0);
        int firstId = List_GetItemId(0);
        if (firstId != -1) {
            LoadNoteContent(firstId);
        }
    } else {
        CleanBlankNotes();
        EnsureAtLeastOneNote();
        RefreshNoteList(L"", L"所有笔记");
        
        int newCount = List_GetCount();
        if (newCount > 0) {
            List_SetSelected(0);
            int firstId = List_GetItemId(0);
            if (firstId != -1) {
                LoadNoteContent(firstId);
            }
        }
    }

    WCHAR alias[128];
    ReadDatabaseAlias(g_currentDbPath, alias, 128);
    
    BOOL isDefaultFilename = (wcsstr(alias, L"db_") != NULL && 
                              wcsstr(alias, L".db") != NULL);
    if (isDefaultFilename && hasAlias) {
        ReadDatabaseAlias(g_currentDbPath, alias, 128);
    }
    
    WCHAR newTitle[512];
    if (g_dbCompatMode) {
        swprintf_s(newTitle, _countof(newTitle), L"SnowLite - 轻雪笔记 - %s [兼容模式]", alias);
    } else {
        swprintf_s(newTitle, _countof(newTitle), L"SnowLite - 轻雪笔记 - %s", alias);
    }
    SetWindowTextW(g_hMainWnd, newTitle);

    UpdateDbSelectCombo();
    CancelSearchDebounceTimer();
    
    int finalCount = List_GetCount();
    if (finalCount == 1) {
        WCHAR displayText[512];
        if (List_GetItemText(0, displayText)) {
            if (wcscmp(displayText, L"(无标题)") == 0) {
                SetFocus(g_hEdit);
            } else {
                SetFocus(g_hSearch);
            }
        } else {
            SetFocus(g_hSearch);
        }
    } else if (finalCount >= 2) {
        SetFocus(g_hSearch);
    } else {
        SetFocus(g_hEdit);
    }
    UpdateStatusBar(L"已切换数据库");
    return TRUE;
}

// 别名输入对话框过程
LRESULT CALLBACK AliasInputProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    #define ID_ALIAS_EDIT 1001

    switch (msg) {
        case WM_CREATE: {
            HICON hIcon = LoadIconW(GetModuleHandle(NULL), MAKEINTRESOURCEW(100));
            if (hIcon) {
                SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hIcon);
                SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hIcon);
            }
            HWND hLabel = CreateWindowW(
                L"STATIC", L"请输入数据库别名（如：工作笔记）：",
                WS_CHILD | WS_VISIBLE, DPIS(10), DPIS(10), DPIS(280), DPIS(20),
                hwnd, NULL, NULL, NULL);

            HWND hAliasEdit = CreateWindowW(
                L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER,
                DPIS(10), DPIS(35), DPIS(280), DPIS(24),
                hwnd, (HMENU)ID_ALIAS_EDIT, NULL, NULL);

            HWND hOkButton = CreateWindowW(
                L"BUTTON", L"确定", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                DPIS(70), DPIS(72), DPIS(80), DPIS(28),
                hwnd, (HMENU)IDOK, NULL, NULL);

            HWND hCancelButton = CreateWindowW(
                L"BUTTON", L"取消", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                DPIS(160), DPIS(72), DPIS(80), DPIS(28),
                hwnd, (HMENU)IDCANCEL, NULL, NULL);

            if (g_hFontMain) {
                SendMessage(hLabel, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessage(hAliasEdit, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessage(hOkButton, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
                SendMessage(hCancelButton, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
            }

            SetFocus(hAliasEdit);
            return 0;
        }

        case WM_COMMAND: {
            if (LOWORD(wParam) == IDOK) {
                HWND hEdit = GetDlgItem(hwnd, ID_ALIAS_EDIT);
                WCHAR alias[128];
                GetWindowTextW(hEdit, alias, 128);

                WCHAR *start = alias;
                while (*start == L' ') start++;

                int len = wcslen(start);
                while (len > 0 && (start[len-1] == L' ' || start[len-1] == L'\t')) {
                    start[--len] = 0;
                }

                if (len == 0) {
                    MessageBoxW(hwnd, L"请输入别名", L"提示", MB_ICONWARNING);
                    SetFocus(hEdit);
                    return TRUE;
                }

                wcscpy(g_newDbAlias, start);
                g_newDbAliasConfirmed = TRUE;

                DestroyWindow(hwnd);
                return TRUE;
            }

            if (LOWORD(wParam) == IDCANCEL) {
                g_newDbAlias[0] = 0;
                g_newDbAliasConfirmed = FALSE;
                DestroyWindow(hwnd);
                return TRUE;
            }
            break;
        }

        case WM_CLOSE:
            g_newDbAlias[0] = 0;
            g_newDbAliasConfirmed = FALSE;
            DestroyWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);

    #undef ID_ALIAS_EDIT
}

void SwitchDatabaseDialog(HWND hwnd, BOOL isNew) {
    if (isNew) {
        static BOOL aliasDlgRegistered = FALSE;
        if (!aliasDlgRegistered) {
            WNDCLASSEXW wc = {0};
            wc.cbSize = sizeof(WNDCLASSEXW);
            wc.lpfnWndProc = AliasInputProc;
            wc.hInstance = GetModuleHandle(NULL);
            wc.hCursor = LoadCursor(NULL, IDC_ARROW);
            wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
            wc.lpszClassName = L"AliasInputDlg";
            if (!RegisterClassExW(&wc)) {
                MessageBoxW(hwnd, L"注册别名对话框类失败", L"错误", MB_ICONERROR);
                return;
            }
            aliasDlgRegistered = TRUE;
        }
        
        if (!EnsureCurrentNoteSaved(hwnd)) {
            return;
        }
        
        g_newDbAlias[0] = 0;
        g_newDbAliasConfirmed = FALSE;
        
        int screenWidth = GetSystemMetrics(SM_CXSCREEN);
        int screenHeight = GetSystemMetrics(SM_CYSCREEN);
        int dlgWidth = DPIS(310);
        int dlgHeight = DPIS(130);
        int x = (screenWidth - dlgWidth) / 2;
        int y = (screenHeight - dlgHeight) / 2;
        
        HWND hDlg = CreateWindowExW(WS_EX_TOPMOST, L"AliasInputDlg", L"新建数据库",
                                    WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                    x, y, dlgWidth, dlgHeight,
                                    hwnd, NULL, GetModuleHandle(NULL), NULL);
        
        if (!hDlg) {
            MessageBoxW(hwnd, L"创建对话框失败", L"错误", MB_ICONERROR);
            return;
        }
        
        EnableWindow(hwnd, FALSE);

        BOOL autoSaveWasActive = FALSE;
        if (g_hMainWnd) {
            autoSaveWasActive = (KillTimer(g_hMainWnd, IDT_AUTOSAVE) != 0);
        }

        MSG msg = {0};
        int getMessageResult;
        while ((getMessageResult = GetMessageW(&msg, NULL, 0, 0)) > 0) {
            if (!IsWindow(hDlg)) break;
            if (!IsDialogMessageW(hDlg, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (!IsWindow(hDlg)) break;
        }
        if (getMessageResult <= 0) {
            if (getMessageResult == 0) {
                PostQuitMessage((int)msg.wParam);
            }
            if (IsWindow(hDlg)) {
                DestroyWindow(hDlg);
            }
            if (autoSaveWasActive && g_hMainWnd) {
                SetTimer(g_hMainWnd, IDT_AUTOSAVE, AUTOSAVE_INTERVAL_MS, NULL);
            }
            EnableWindow(hwnd, TRUE);
            if (getMessageResult == -1) {
                MessageBoxW(hwnd, L"数据库对话框消息循环发生错误。",
                            L"错误", MB_ICONERROR);
            }
            return;
        }

        if (autoSaveWasActive && g_hMainWnd) {
            SetTimer(g_hMainWnd, IDT_AUTOSAVE, AUTOSAVE_INTERVAL_MS, NULL);
        }

        EnableWindow(hwnd, TRUE);
        SetForegroundWindow(hwnd);
        BringWindowToTop(hwnd);
        SetFocus(hwnd);
        
        if (g_newDbAliasConfirmed && wcslen(g_newDbAlias) > 0) {
            WCHAR filename[256];
            CreateDirectoryW(g_databasesDir, NULL);
            if (!GenerateDbFilename(filename, 256)) {
                MessageBoxW(hwnd, L"无法生成唯一的数据库文件名。",
                            L"创建失败", MB_ICONERROR);
                return;
            }
            
            WCHAR fullPath[MAX_PATH * 2];
            swprintf_s(fullPath, _countof(fullPath), L"%s\\%s", g_databasesDir, filename);

            if (OpenOrCreateDatabase(fullPath)) {
                WriteDatabaseAlias(fullPath, g_newDbAlias);

                WCHAR newTitle[512];
                swprintf_s(newTitle, _countof(newTitle), L"SnowLite - 轻雪笔记 - %s", g_newDbAlias);
                SetWindowTextW(g_hMainWnd, newTitle);
                UpdateDbSelectCombo();

                WCHAR statusMsg[256];
                swprintf_s(statusMsg, _countof(statusMsg), L"数据库 \"%s\" 创建成功", g_newDbAlias);
                UpdateStatusBar(statusMsg);
            } else {
                MessageBoxW(hwnd, L"无法创建数据库文件，请检查磁盘空间和权限。",
                            L"创建失败", MB_ICONERROR);
            }
        }
        
        BringWindowToTop(hwnd);
        SetForegroundWindow(hwnd);
        InvalidateRect(hwnd, NULL, TRUE);
        UpdateWindow(hwnd);
        
    } else {
        if (!EnsureCurrentNoteSaved(hwnd)) {
            return;
        }
        
        WCHAR fileName[MAX_PATH] = L"";
        OPENFILENAMEW ofn = {0};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd;
        ofn.lpstrFilter = L"数据库文件\0*.db\0所有文件\0*.*\0";
        ofn.lpstrFile = fileName;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrTitle = L"打开数据库";
        ofn.Flags = OFN_FILEMUSTEXIST;
        if (GetOpenFileNameW(&ofn)) {
            OpenOrCreateDatabase(fileName);
        }
    }
}

void InitDatabase(void) {
    {
        WCHAR exeDir[MAX_PATH * 2] = {0};
        wcscpy_s(exeDir, _countof(exeDir), g_currentDbPath);
        WCHAR *lastSlash = wcsrchr(exeDir, L'\\');
        if (lastSlash) {
            *lastSlash = 0;
            wcscpy_s(g_databasesDir, _countof(g_databasesDir), exeDir);
        } else {
            wcscpy_s(g_databasesDir, _countof(g_databasesDir), L"databases");
        }
        CreateDirectoryW(g_databasesDir, NULL);
    }
    
    if (!OpenOrCreateDatabase(g_currentDbPath)) {
        MessageBoxW(NULL, L"无法打开默认数据库，程序将退出。",
                    L"致命错误", MB_ICONERROR);
        exit(1);
    }
}

// ==================== 核心函数：刷新笔记列表 ====================
void RefreshNoteList(const WCHAR *keyword, const WCHAR *tagFilter) {
    List_Clear();
    UpdateNoteTotalCountCache();

    char *keywordUTF8 = NULL;
    char *tagFilterUTF8 = NULL;

    if (keyword && wcslen(keyword) > 0) {
        keywordUTF8 = WideToUTF8(keyword);
    }
    if (tagFilter && wcslen(tagFilter) > 0 && wcscmp(tagFilter, L"所有笔记") != 0) {
        tagFilterUTF8 = WideToUTF8(tagFilter);
    }

    int useFts = (g_fts5Available && g_searchMode == 0 &&
                  keyword && wcslen(keyword) >= 3 && keywordUTF8 != NULL);
    int hasTagFilter = (tagFilterUTF8 != NULL);

    char ftsQuery[1024];
    const char *sql;

    if (useFts) EscapeFts5Query(keywordUTF8, ftsQuery, sizeof(ftsQuery));

    if (useFts && !hasTagFilter) {
        sql = "SELECT id, title, marked, encrypted, read_only FROM notes "
              "WHERE id IN (SELECT rowid FROM notes_fts WHERE notes_fts MATCH ?1) "
              "ORDER BY marked DESC, id DESC;";
    } else if (useFts && hasTagFilter) {
        sql = "SELECT DISTINCT n.id, n.title, n.marked, n.encrypted, n.read_only "
              "FROM notes n "
              "LEFT JOIN note_tags nt ON n.id = nt.note_id "
              "LEFT JOIN tags t ON nt.tag_id = t.id "
              "WHERE n.id IN (SELECT rowid FROM notes_fts WHERE notes_fts MATCH ?1) "
              "  AND t.name = ?3 "
              "ORDER BY n.marked DESC, n.id DESC;";
    } else if (!hasTagFilter) {
        sql = "SELECT id, title, marked, encrypted, read_only FROM notes "
              "WHERE (CASE "
              "         WHEN ?1 IS NULL THEN 1 "
              "         WHEN ?2 = 2 THEN lower(title) = lower(?1) "
              "         WHEN ?2 = 1 THEN instr(title, ?1) > 0 "
              "                           OR instr(COALESCE(plain_text, ''), ?1) > 0 "
              "         ELSE instr(lower(title), lower(?1)) > 0 "
              "              OR instr(lower(COALESCE(plain_text, '')), lower(?1)) > 0 "
              "       END) "
              "ORDER BY marked DESC, id DESC;";
    } else {
        sql = "SELECT DISTINCT n.id, n.title, n.marked, n.encrypted, n.read_only "
              "FROM notes n "
              "LEFT JOIN note_tags nt ON n.id = nt.note_id "
              "LEFT JOIN tags t ON nt.tag_id = t.id "
              "WHERE (CASE "
              "         WHEN ?1 IS NULL THEN 1 "
              "         WHEN ?2 = 2 THEN lower(n.title) = lower(?1) "
              "         WHEN ?2 = 1 THEN instr(n.title, ?1) > 0 "
              "                           OR instr(COALESCE(n.plain_text, ''), ?1) > 0 "
              "         ELSE instr(lower(n.title), lower(?1)) > 0 "
              "              OR instr(lower(COALESCE(n.plain_text, '')), lower(?1)) > 0 "
              "       END) "
              "  AND t.name = ?3 "
              "ORDER BY n.marked DESC, n.id DESC;";
    }

    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK && useFts) {
        if (stmt) { sqlite3_finalize(stmt); stmt = NULL; }
        useFts = 0;
        if (!hasTagFilter) {
            sql = "SELECT id, title, marked, encrypted, read_only FROM notes "
                  "WHERE (CASE "
                  "         WHEN ?1 IS NULL THEN 1 "
                  "         WHEN ?2 = 2 THEN lower(title) = lower(?1) "
                  "         WHEN ?2 = 1 THEN instr(title, ?1) > 0 "
                  "                           OR instr(COALESCE(plain_text, ''), ?1) > 0 "
                  "         ELSE instr(lower(title), lower(?1)) > 0 "
                  "              OR instr(lower(COALESCE(plain_text, '')), lower(?1)) > 0 "
                  "       END) "
                  "ORDER BY marked DESC, id DESC;";
        } else {
            sql = "SELECT DISTINCT n.id, n.title, n.marked, n.encrypted, n.read_only "
                  "FROM notes n "
                  "LEFT JOIN note_tags nt ON n.id = nt.note_id "
                  "LEFT JOIN tags t ON nt.tag_id = t.id "
                  "WHERE (CASE "
                  "         WHEN ?1 IS NULL THEN 1 "
                  "         WHEN ?2 = 2 THEN lower(n.title) = lower(?1) "
                  "         WHEN ?2 = 1 THEN instr(n.title, ?1) > 0 "
                  "                           OR instr(COALESCE(n.plain_text, ''), ?1) > 0 "
                  "         ELSE instr(lower(n.title), lower(?1)) > 0 "
                  "              OR instr(lower(COALESCE(n.plain_text, '')), lower(?1)) > 0 "
                  "       END) "
                  "  AND t.name = ?3 "
                  "ORDER BY n.marked DESC, n.id DESC;";
        }
        rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
    }
    if (rc != SQLITE_OK) {
        free(keywordUTF8);
        free(tagFilterUTF8);
        return;
    }

    if (useFts) {
        sqlite3_bind_text(stmt, 1, ftsQuery, -1, SQLITE_TRANSIENT);
    } else {
        if (keywordUTF8) {
            sqlite3_bind_text(stmt, 1, keywordUTF8, -1, SQLITE_TRANSIENT);
        } else {
            sqlite3_bind_null(stmt, 1);
        }
        sqlite3_bind_int(stmt, 2, g_searchMode);
    }
    if (hasTagFilter) {
        sqlite3_bind_text(stmt, 3, tagFilterUTF8, -1, SQLITE_TRANSIENT);
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        if (g_noteItemCount >= g_noteItemCapacity) {
            int newCap = g_noteItemCapacity ? g_noteItemCapacity * 2 : 512;
            if (newCap < g_noteItemCapacity || (size_t)newCap > SIZE_MAX / sizeof(NoteListItem)) break;
            NoteListItem *newItems = (NoteListItem*)realloc(g_noteItems, (size_t)newCap * sizeof(NoteListItem));
            if (!newItems) break;
            g_noteItems = newItems;
            g_noteItemCapacity = newCap;
        }

        int id = sqlite3_column_int(stmt, 0);
        const char *title = (const char*)sqlite3_column_text(stmt, 1);
        int marked = sqlite3_column_int(stmt, 2);
        int encrypted = sqlite3_column_int(stmt, 3);
        int readOnly = sqlite3_column_int(stmt, 4);

        WCHAR wtitle[256];
        if (!title || title[0] == '\0') {
            wcscpy(wtitle, L"(无标题)");
        } else {
            UTF8ToWide(title, wtitle, 256);
        }

        WCHAR prefix[16] = L"";
        if (readOnly) wcscat(prefix, L"·");
        if (encrypted) wcscat(prefix, L"!");
        if (marked) wcscat(prefix, L"*");

        NoteListItem *item = &g_noteItems[g_noteItemCount];
        item->id = id;
        if (prefix[0]) {
            _snwprintf_s(item->display, 512, _TRUNCATE, L"%s %s", prefix, wtitle);
        } else {
            wcsncpy(item->display, wtitle, 511);
            item->display[511] = 0;
        }
        g_noteItemCount++;
    }
    sqlite3_finalize(stmt);

    ListView_SetItemCountEx(g_hList, g_noteItemCount, 0);
    free(keywordUTF8);
    free(tagFilterUTF8);

    if (g_noteItemCount > 0) {
        BOOL currentFound = FALSE;

        if (g_currentNoteId != -1) {
            int idx = List_FindIndexById(g_currentNoteId);
            if (idx >= 0) {
                List_SetSelected(idx);
                currentFound = TRUE;
            }
        }

        if (!currentFound && g_savedSelectedNoteId != -1) {
            int idx = List_FindIndexById(g_savedSelectedNoteId);
            if (idx >= 0) {
                List_SetSelected(idx);
                if (g_savedTopIndex >= 0 && g_savedTopIndex < g_noteItemCount) {
                    List_SetTopIndex(g_savedTopIndex);
                }
                LoadNoteContent(g_savedSelectedNoteId);
                currentFound = TRUE;
            }
            g_savedSelectedNoteId = -1;
        }

        if (!currentFound) {
            List_SetSelected(0);
            int firstId = List_GetItemId(0);
            if (firstId != -1) {
                LoadNoteContent(firstId);
            }
        }
    } else {
        List_ClearSelection();
        UpdateStatusBar(L"没有匹配的笔记");
    }
}

// ==================== 加载笔记内容 ====================
void LoadNoteContent(int noteId) {
    g_loadingNote = TRUE;
    int oldIsReadOnly = 0;
    int newIsEncrypted = 0;
    sqlite3_stmt *checkStmt = NULL;
    
    if (g_currentNoteId != -1 && g_currentNoteId != noteId) {
        const char *oldCheckSql = "SELECT read_only FROM notes WHERE id = ?;";
        if (sqlite3_prepare_v2(g_db, oldCheckSql, -1, &checkStmt, NULL) == SQLITE_OK) {
            sqlite3_bind_int(checkStmt, 1, g_currentNoteId);
            if (sqlite3_step(checkStmt) == SQLITE_ROW) {
                oldIsReadOnly = sqlite3_column_int(checkStmt, 0);
            }
            sqlite3_finalize(checkStmt);
            checkStmt = NULL;
        }
    }

    if (g_currentNoteId != -1 && g_currentNoteId != noteId) {
        if (!oldIsReadOnly && g_noteDirty) {
            if (!SaveCurrentNote()) {
                /* 串台拦截已由 SaveCurrentNote 提示，仅在其他写库失败时补提示 */
                if (!g_bSilentMode && g_currentNoteId == g_editBoundNoteId) {
                    MessageBoxW(g_hMainWnd, L"当前笔记保存失败，已取消切换。", L"保存失败", MB_ICONWARNING);
                }
                
                int listCount = List_GetCount();
                for (int i = 0; i < listCount; i++) {
                    if (List_GetItemId(i) == g_currentNoteId) {
                        List_SetSelected(i);
                        break;
                    }
                }
                
                g_loadingNote = FALSE;
                return;
            }
        }
    }

    /* 从这里开始编辑区内容将被替换：先解绑，加载成功后才重新绑定。
       中途任何 return 都不得让"半新半旧"的编辑区内容带上绑定。 */
    g_editBoundNoteId = -1;

    const char *sql = "SELECT read_only, encrypted, title, content FROM notes WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        SetWindowTextW(g_hTagEdit, L"");
        SendMessage(g_hTagEdit, EM_SETREADONLY, TRUE, 0);
        EnableWindow(g_hTagEdit, FALSE);
        g_editBoundNoteId = g_currentNoteId;   /* 内容未实际替换，恢复旧绑定 */
        g_loadingNote = FALSE;
        return;
    }
    
    sqlite3_bind_int(stmt, 1, noteId);
    
    int readOnly = 0;
    const char *title = NULL;
    const char *content = NULL;
    
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        readOnly = sqlite3_column_int(stmt, 0);
        newIsEncrypted = sqlite3_column_int(stmt, 1);
        title = (const char*)sqlite3_column_text(stmt, 2);
        content = (const char*)sqlite3_column_text(stmt, 3);
    } else {
        sqlite3_finalize(stmt);
        SetPlainEditTextWithDefaultFormat(g_hEdit, L"");
        SetWindowTextW(g_hTagEdit, L"");
        SendMessage(g_hTagEdit, EM_SETREADONLY, TRUE, 0);
        EnableWindow(g_hTagEdit, FALSE);
        g_currentNoteId = -1;
        g_currentNoteTitle[0] = 0;
        g_loadingNote = FALSE;
        g_noteDirty = FALSE;
        UpdateSaveStateStatus();
        return;
    }
    
    InvalidateSearchSelection();
    SendMessage(g_hEdit, EM_SETREADONLY, FALSE, 0);
    
    if (newIsEncrypted) {
        SetPlainEditTextWithDefaultFormat(
            g_hEdit,
            L"【本笔记已设置密码锁定】\n\n请输入密码解锁后查看内容。");
        SendMessage(g_hEdit, EM_SETREADONLY, TRUE, 0);
        SetWindowTextW(g_hTagEdit, L"");
        SendMessage(g_hTagEdit, EM_SETREADONLY, TRUE, 0);
        EnableWindow(g_hTagEdit, FALSE);
        g_currentNoteId = noteId;
        g_editBoundNoteId = noteId;
        wcscpy(g_currentNoteTitle, L"(已锁定)");
        g_loadingNote = FALSE;
        g_noteDirty = FALSE; 
        UpdateSaveStateStatus();
        InvalidateRect(g_hEdit, NULL, TRUE);
        UpdateWindow(g_hEdit);
        sqlite3_finalize(stmt);
        return;
    }
    
    BOOL loaded = FALSE;
    UTF8ToWide(title ? title : "", g_currentNoteTitle, 256);

    // 加载期间禁止重绘：EM_STREAMIN 分块流入时 RichEdit 会边排版边部分重绘，
    // 长笔记产生多次可见的中间画面（闪烁数次）；连同只读切换、选区同步、
    // 滚回顶部等后续操作一并静默执行，最后恢复重绘一次性绘制成品
    SendMessage(g_hEdit, WM_SETREDRAW, FALSE, 0);

    if (content && content[0]) {
        if (content[0] == '{' && strncmp(content, "{\\rtf", 5) == 0) {
            /* Win7 兼容：库里的 \pngblip 转成 \wmetafile8 再流入（Win8+ 返回 NULL）。
               Win8+ 走原生路径，字节原样流入，不做任何尺寸改写。

               【为什么不做 DPI 归一化】2026-09-13 实测结论：
               \picwgoal/\pichgoal 的单位是 twips（1/20 点），本身是**物理**单位，
               RichEdit 随屏幕 DPI 放大它是**正确**行为——325.5pt 在 192 DPI 下
               = 868px = 114.83mm，与 Win7 侧 WMF 的 HIMETRIC 物理尺寸一致，
               视觉大小恒定（这正是我们想要的）。
               若按 96/dpi 去"归一化"，等于把图片**物理尺寸缩小一半**（325.5pt
               → 162.75pt），是明确的负收益，故已撤销该路径。 */
            char *compatRtf = RichEditNeedsImageCompat() ? CompatRtfBlipsToWmf(content) : NULL;
            const char *srcRtf = compatRtf ? compatRtf : content;
            RtfInBuffer in = {0};
            EDITSTREAM es = {0};
            in.data = srcRtf;
            in.len = strlen(srcRtf);
            in.pos = 0;
            es.dwCookie = (DWORD_PTR)&in;
            es.pfnCallback = EditStreamInCallback;
            SendMessage(g_hEdit, EM_STREAMIN, SF_RTF, (LPARAM)&es);
            free(compatRtf);
            if (es.dwError == 0 && in.pos == in.len) {
                loaded = TRUE;
            }
        } else {
            char *rtfContent = ConvertPlainToRtf(content);
            if (rtfContent && rtfContent[0]) {
                RtfInBuffer in = {0};
                EDITSTREAM es = {0};
                in.data = rtfContent;
                in.len = strlen(rtfContent);
                in.pos = 0;
                es.dwCookie = (DWORD_PTR)&in;
                es.pfnCallback = EditStreamInCallback;
                SendMessage(g_hEdit, EM_STREAMIN, SF_RTF, (LPARAM)&es);
                if (es.dwError == 0 && in.pos == in.len) {
                    loaded = TRUE;
                }
                free(rtfContent);
            }
        }
        
        if (!loaded) {
            int wlen = MultiByteToWideChar(CP_UTF8, 0, content, -1, NULL, 0);
            WCHAR *wcontent = NULL;
            if (wlen > 0) {
                wcontent = (WCHAR*)calloc(wlen, sizeof(WCHAR));
            }
            if (wcontent) {
                MultiByteToWideChar(CP_UTF8, 0, content, -1, wcontent, wlen);
                SetPlainEditTextWithDefaultFormat(g_hEdit, wcontent);
                free(wcontent);
            } else {
                SetPlainEditTextWithDefaultFormat(g_hEdit, L"");
            }
            UpdateStatusBar(L"RTF内容异常，已按纯文本方式加载");
        }
    } else {
        SetPlainEditTextWithDefaultFormat(g_hEdit, L"");
    }
    
    SendMessage(g_hEdit, EM_SETREADONLY, readOnly, 0);
    SendMessage(g_hTagEdit, EM_SETREADONLY, readOnly, 0);
    EnableWindow(g_hTagEdit, !readOnly);
    g_currentNoteId = noteId;
    g_editBoundNoteId = noteId;   /* 编辑区内容已确为该笔记，恢复绑定 */
    g_noteDirty = FALSE;
    
    if (wcslen(g_lastSearchKeyword) > 0) {
        HighlightSearchText();
    } else if (readOnly) {
        UpdateStatusBar(L"当前笔记为只读模式");
    } else {
        UpdateSaveStateStatus(); 
    }
    
    sqlite3_finalize(stmt);
    
    const char *sqlTags = "SELECT t.name FROM tags t JOIN note_tags nt ON t.id = nt.tag_id WHERE nt.note_id = ?;";
    rc = sqlite3_prepare_v2(g_db, sqlTags, -1, &stmt, NULL);
    if (rc == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, noteId);
        WCHAR tagsStr[512] = {0};
        int first = 1;
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const char *tag = (const char*)sqlite3_column_text(stmt, 0);
            WCHAR wtag[128] = {0};
            if (tag) UTF8ToWide(tag, wtag, 128);
            size_t tagLen = wcslen(wtag);
            size_t curLen = wcslen(tagsStr);
            size_t need = tagLen + (first ? 0 : 1);
            if (curLen + need >= 512) break;
            if (!first) wcscat_s(tagsStr, 512, L",");
            wcscat_s(tagsStr, 512, wtag);
            first = 0;
        }
        SetWindowTextW(g_hTagEdit, tagsStr);
        sqlite3_finalize(stmt);
    } else {
        SetWindowTextW(g_hTagEdit, L"");
    }

    // ===== 修复 #2：强制同步选区，让 CFE_LINK 等 charFormat 就绪 =====
    // msftedit 在 EM_STREAMIN 后，内部状态机有时延；强行设一次再取消
    // 可以让后续 EM_GETCHARFORMAT 立即可用，解决"切回笔记右键探测不到链接"
    if (g_hEdit) {
        SendMessage(g_hEdit, EM_SETSEL, -1, -1);   // 取消选区
        SendMessage(g_hEdit, EM_SETSEL, 0, 0);     // 触发内部状态同步
        SendMessage(g_hEdit, EM_SETSEL, -1, -1);   // 再取消
        SendMessage(g_hEdit, EM_HIDESELECTION, FALSE, 0);  // 保持选区高亮始终显示（与其他处一致）
    }

    // EM_STREAMIN 后 RichEdit 保留旧滚动位置，EM_SETSEL 的自动滚动不可靠；
    // 无搜索关键词时显式滚动到顶部，有搜索关键词时由 HighlightSearchText 负责定位
    if (g_hEdit && wcslen(g_lastSearchKeyword) == 0) {
        SendMessage(g_hEdit, EM_SETSEL, 0, 0);
        SendMessage(g_hEdit, EM_SCROLLCARET, 0, 0);
    }

    // 恢复重绘并一次性完整绘制（RDW_FRAME 连滚动条一起刷新）
    SendMessage(g_hEdit, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(g_hEdit, NULL, NULL,
                 RDW_INVALIDATE | RDW_UPDATENOW | RDW_FRAME | RDW_ERASE);

    g_loadingNote = FALSE;

    // 载入完成后为 [笔记标题] 形式的方括号内部链接着色（黑红）
    ApplyBracketLinkColors(g_hEdit);
}

// ==================== RTF 流输出回调函数 ====================
static DWORD CALLBACK EditStreamOutCallback(DWORD_PTR dwCookie, LPBYTE pbBuff, LONG cb, LONG *pcb) {
    RtfOutBuffer *out = (RtfOutBuffer*)dwCookie;

    if (!pcb) return 1;
    *pcb = 0;

    if (!out || !pbBuff || cb <= 0) return 0;
    
    size_t need = out->len + cb + 1;
    if (need > out->cap) {
        size_t newCap = out->cap * 2;
        if (newCap < need) newCap = need;
        if (newCap > 64 * 1024 * 1024) {
            out->failed = TRUE;
            out->overflow = TRUE;
            return 1;
        }
        char *newData = (char*)realloc(out->data, newCap);
        if (!newData) {
            out->failed = TRUE;
            return 1;
        }
        out->data = newData;
        out->cap = newCap;
    }

    memcpy(out->data + out->len, pbBuff, cb);
    out->len += cb;
    out->data[out->len] = 0;
    *pcb = cb;
    return 0;
}

// ==================== RTF 流输入回调函数 ====================
static DWORD CALLBACK EditStreamInCallback(DWORD_PTR dwCookie, LPBYTE pbBuff, LONG cb, LONG *pcb) {
    RtfInBuffer *in = (RtfInBuffer*)dwCookie;
    size_t remain;
    size_t copyLen;

    if (!pcb) return 1;
    *pcb = 0;
    if (IsBackfillStopRequested()) return ERROR_OPERATION_ABORTED;

    if (!in || !pbBuff || cb <= 0 || in->pos >= in->len) return 0;

    remain = in->len - in->pos;
    copyLen = remain < (size_t)cb ? remain : (size_t)cb;
    memcpy(pbBuff, in->data + in->pos, copyLen);
    in->pos += copyLen;
    *pcb = (LONG)copyLen;
    return 0;
}

// ==================== 新建笔记 ====================
void NewNote(void) {
    if (!EnsureCurrentNoteSaved(g_hMainWnd)) {
        return;
    }
    
    SetWindowTextW(g_hSearch, L"");
    CancelSearchDebounceTimer();
    
    wcscpy(g_lastSearchKeyword, L"");
    SendMessage(g_hTagFilter, CB_SETCURSEL, 0, 0);
    
    const char *sql = "INSERT INTO notes (title, content, plain_text, modified) VALUES (?, '', '', CURRENT_TIMESTAMP);";
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) return;
    
    sqlite3_bind_text(stmt, 1, "(无标题)", -1, SQLITE_STATIC);
    
    int newNoteId = -1;
    if (sqlite3_step(stmt) == SQLITE_DONE) {
        newNoteId = (int)sqlite3_last_insert_rowid(g_db);
    }
    sqlite3_finalize(stmt);
    
    if (newNoteId == -1) return;
    
    RefreshNoteList(L"", L"所有笔记");
    
    int count = List_GetCount();
    for (int i = 0; i < count; i++) {
        int noteId = List_GetItemId(i);
        if (noteId == newNoteId) {
            List_SetSelected(i);
            break;
        }
    }
    
    LoadNoteContent(newNoteId);
    
    UpdateStatusBar(L"新建笔记");
    g_noteDirty = FALSE;
    SetFocus(g_hEdit);
}

// ==================== 保存笔记 ====================

/* 附件链接在编辑区文本流里表现为：
       » HYPERLINK "snowlite://file/旧名"新名\r
   域指令（旧名）与域结果（显示名）可能不一致 —— 用户手工改了显示名后，
   域指令不会跟着变，直接入库就会"显示名改了、数据库里的文件名没改"。
   下面两个函数在保存时按文档顺序把域指令同步为显示名：
     1) CollectAttachmentDisplayNames：从编辑区文本取出每个附件域的显示名；
     2) SyncAttachmentFieldNamesInRtf：按同样顺序改写导出 RTF 里的域指令名。
   任一处结构异常就整体放弃同步（返回 NULL / 0），绝不产出半截 RTF。 */

static BOOL AttachFieldMarkerIsBoundary(WCHAR ch) {
    return (ch >= 0xFDD0 && ch <= 0xFDEF) || ch == 0xFFFE || ch == 0xFFFF;
}

/* 求某个附件域"显示文本"的结束位置：从 d 起扫到行尾 / 域边界 / 下一个域指令起点。
   同一行有多个附件域时，还必须把属于下一个域的行首标记（» 或 >>）连同分隔
   空白一并排除 —— 否则前一个域的显示名会吞成 "A显示  »"，保存同步就会把
   这个错误名字写进数据库。仅在确实存在后续域时才回退，避免误裁显示名本身。 */
static const WCHAR *AttachDisplayEnd(const WCHAR *d, const WCHAR *kField) {
    const WCHAR *e = d;
    while (*e && *e != L'\r' && *e != L'\n' &&
           !AttachFieldMarkerIsBoundary(*e)) {
        e++;
    }
    const WCHAR *nextField = wcsstr(d, kField);
    if (nextField && nextField < e) {
        e = nextField;
        while (e > d && (e[-1] == L' ' || e[-1] == L'\t')) e--;
        if (e - d >= 2 && e[-1] == L'>' && e[-2] == L'>') {
            e -= 2;
        } else if (e > d && e[-1] == (WCHAR)0x00BB) {
            e--;
        }
        while (e > d && (e[-1] == L' ' || e[-1] == L'\t')) e--;
    }
    return e;
}

/* 从一行**原始**文本流（含 RichEdit 域指令文本）里取出附件域的
   域指令名与显示名。cpInLine 为点击位置在行内的偏移（<0 表示取第一个域）。

   为什么不用 "» " 前缀匹配：Win7 的 RichEdit 4.1 与 Win10 的 msftedit 在
   文本流形态上不一致 —— \u187? 的 ANSI 回退符可能被留下、fldinst 组的前导
   空格可能缺失，导致 "»" 后面紧跟的不是空格。旧实现先剥域指令再按
   ATTACH_MARK（» + 空格）匹配，在这些变体下一律失败，表现为
   「无法从行中提取有效文件名或路径非法」。这里直接定位域指令，
   两种控件版本行为一致。 */
static BOOL ExtractAttachmentNamesInLine(const WCHAR *rawLine, int cpInLine,
                                         WCHAR *fieldName, size_t fieldCch,
                                         WCHAR *displayName, size_t displayCch) {
    static const WCHAR kField[] = L"HYPERLINK \"snowlite://file/";
    const size_t kFieldLen = sizeof(kField) / sizeof(kField[0]) - 1;

    if (!rawLine) return FALSE;
    if (fieldName && fieldCch) fieldName[0] = 0;
    if (displayName && displayCch) displayName[0] = 0;

    const WCHAR *p = rawLine;
    int bestDist = INT_MAX;
    BOOL found = FALSE;

    while ((p = wcsstr(p, kField)) != NULL) {
        const WCHAR *nameStart = p + kFieldLen;
        const WCHAR *closeQuote = wcschr(nameStart, L'"');
        if (!closeQuote) return FALSE;   /* 域指令没有闭合引号：结构异常 */

        /* 域结果（显示文本）：跳过域边界标记，取到行尾 / 下一个域边界 /
           下一个域指令起点为止 —— 同一行有多个附件域时，后一个域的指令文本
           与行首标记绝不能算进前一个域的显示名里。 */
        const WCHAR *d = closeQuote + 1;
        while (*d && AttachFieldMarkerIsBoundary(*d)) d++;
        const WCHAR *e = AttachDisplayEnd(d, kField);
        const WCHAR *ds = d;
        while (ds < e && (*ds == L' ' || *ds == L'\t')) ds++;
        const WCHAR *de = e;
        while (de > ds && (de[-1] == L' ' || de[-1] == L'\t')) de--;

        int spanStart = (int)(p - rawLine);
        int spanEnd = (int)(e - rawLine);
        int dist;
        if (cpInLine < 0) {
            dist = 0;
        } else if (cpInLine >= spanStart && cpInLine <= spanEnd) {
            dist = 0;
        } else {
            dist = (cpInLine < spanStart) ? (spanStart - cpInLine)
                                          : (cpInLine - spanEnd);
        }

        if (dist < bestDist) {
            bestDist = dist;
            found = TRUE;
            if (fieldName && fieldCch) {
                size_t n = (size_t)(closeQuote - nameStart);
                if (n >= fieldCch) n = fieldCch - 1;
                memcpy(fieldName, nameStart, n * sizeof(WCHAR));
                fieldName[n] = 0;
            }
            if (displayName && displayCch) {
                size_t n = (size_t)(de - ds);
                if (n >= displayCch) n = displayCch - 1;
                memcpy(displayName, ds, n * sizeof(WCHAR));
                displayName[n] = 0;
            }
            if (dist == 0) break;
        }
        p = closeQuote + 1;
    }
    return found;
}

/* 返回附件域个数；namesOut 指向等长的指针数组（NULL 表示该域不改写）。
   返回 -1 表示文本结构异常，调用方必须放弃同步。 */
static int CollectAttachmentDisplayNames(const WCHAR *rawText, WCHAR ***namesOut) {
    static const WCHAR kField[] = L"HYPERLINK \"snowlite://file/";
    const size_t kFieldLen = sizeof(kField) / sizeof(kField[0]) - 1;

    if (!rawText || !namesOut) return -1;
    *namesOut = NULL;

    WCHAR **names = NULL;
    int count = 0, cap = 0;

    const WCHAR *p = rawText;
    while ((p = wcsstr(p, kField)) != NULL) {
        p += kFieldLen;
        const WCHAR *closeQuote = wcschr(p, L'"');
        if (!closeQuote) goto fail;   /* 域指令没有闭合引号：结构异常 */

        /* 域结果文本：跳过域边界标记后取到行尾 / 下一个域边界 / 下一个域指令起点。
           同一行有多个附件域时必须在此截断，否则前一个域的"显示名"会把
           后一个域的指令文本与行首标记一并吞进去，保存时就会把乱码写进数据库。 */
        const WCHAR *d = closeQuote + 1;
        while (*d && AttachFieldMarkerIsBoundary(*d)) d++;
        const WCHAR *e = AttachDisplayEnd(d, kField);

        /* 与右键/单击打开保持一致：去掉首尾空格与制表符 */
        while (d < e && (*d == L' ' || *d == L'\t')) d++;
        while (e > d && (e[-1] == L' ' || e[-1] == L'\t')) e--;

        size_t len = (size_t)(e - d);
        WCHAR *name = NULL;
        if (len > 0 && len < MAX_PATH * 2) {
            name = (WCHAR*)malloc((len + 1) * sizeof(WCHAR));
            if (!name) goto fail;
            memcpy(name, d, len * sizeof(WCHAR));
            name[len] = 0;
            if (!IsValidFileName(name)) {
                /* 显示名不是合法文件名：不改写这一处，保留原域指令 */
                free(name);
                name = NULL;
            }
        }

        if (count == cap) {
            int newCap = cap ? cap * 2 : 8;
            WCHAR **grown = (WCHAR**)realloc(names, (size_t)newCap * sizeof(WCHAR*));
            if (!grown) { free(name); goto fail; }
            names = grown;
            cap = newCap;
        }
        names[count++] = name;
        p = closeQuote + 1;
    }

    if (count == 0) {
        free(names);
        return 0;
    }
    *namesOut = names;
    return count;

fail:
    for (int i = 0; i < count; i++) free(names[i]);
    free(names);
    return -1;
}

static void FreeAttachmentDisplayNames(WCHAR **names, int count) {
    if (!names) return;
    for (int i = 0; i < count; i++) free(names[i]);
    free(names);
}

/* 按文档顺序改写 RTF 里每个 snowlite://file/ 域指令的文件名。
   只认紧跟在 `HYPERLINK "` 之后的出现位置 —— 正文里字面写出的
   snowlite://file/... 属于用户内容，绝不能被当成域指令改写。
   域个数与编辑区不一致、或出现位置不是域指令时整体放弃
   （返回 NULL，调用方保留原 RTF）。 */
static BOOL RtfHitIsFieldInstruction(const char *rtf, const char *hit) {
    static const char kInst[] = "HYPERLINK \"";
    const size_t kInstLen = sizeof(kInst) - 1;
    static const char kFldInst[] = "\\fldinst";
    const size_t kFldInstLen = sizeof(kFldInst) - 1;
    const size_t kLookback = 64;

    if (hit - rtf < (ptrdiff_t)kInstLen) return FALSE;
    if (strncmp(hit - kInstLen, kInst, kInstLen) != 0) return FALSE;

    /* 真域的指令文本一定在 {\*\fldinst ...} 组里；正文里字面写出的
       HYPERLINK "snowlite://file/..." 前面没有 \fldinst，必须排除。 */
    size_t avail = (size_t)(hit - rtf);
    size_t scan = avail < kLookback ? avail : kLookback;
    for (size_t i = 0; i + kFldInstLen <= scan; i++) {
        const char *p = hit - i - kFldInstLen;
        if (strncmp(p, kFldInst, kFldInstLen) == 0) return TRUE;
        if (*p == '}') return FALSE;   /* 已被组闭合：不是域指令 */
    }
    return FALSE;
}

static char *SyncAttachmentFieldNamesInRtf(const char *rtf, WCHAR **names, int count) {
    static const char kPrefix[] = "snowlite://file/";
    const size_t kPrefixLen = sizeof(kPrefix) - 1;

    if (!rtf || !names || count <= 0) return NULL;

    /* 先数一遍：数量对不上说明编辑区与导出 RTF 不同步，绝不能按下标乱改 */
    int rtfCount = 0;
    for (const char *s = rtf; (s = strstr(s, kPrefix)) != NULL; s += kPrefixLen) {
        if (!RtfHitIsFieldInstruction(rtf, s)) return NULL;   /* 正文字面量：整体放弃 */
        rtfCount++;
    }
    if (rtfCount != count) return NULL;

    size_t need = strlen(rtf) + 1;
    for (int i = 0; i < count; i++) {
        if (names[i]) need += wcslen(names[i]) * 9 + 64;   /* 最坏 \u-32768? = 9 字节/字 */
    }
    char *out = (char*)malloc(need);
    if (!out) return NULL;
    out[0] = 0;
    size_t w = 0;

    const char *cur = rtf;
    for (int i = 0; i < count; i++) {
        const char *hit = strstr(cur, kPrefix);
        if (!hit || !RtfHitIsFieldInstruction(rtf, hit)) { free(out); return NULL; }
        const char *nameStart = hit + kPrefixLen;
        const char *nameEnd = strchr(nameStart, '"');
        if (!nameEnd) { free(out); return NULL; }

        /* 域指令里可能带一层子目录（"子目录/文件名"）：只改写最后一个 '/' 之后的
           文件名段，目录前缀原样保留 —— 否则保存时会把目录写丢。 */
        const char *segStart = nameStart;
        for (const char *q = nameStart; q < nameEnd; q++) {
            if (*q == '/') segStart = q + 1;
        }

        size_t headLen = (size_t)(segStart - cur);
        if (w + headLen + 1 >= need) { free(out); return NULL; }
        memcpy(out + w, cur, headLen);
        w += headLen;
        out[w] = 0;

        if (names[i]) {
            if (!AppendEscapedRtfW(out, need, &w, names[i])) { free(out); return NULL; }
        } else {
            size_t keepLen = (size_t)(nameEnd - segStart);
            if (w + keepLen + 1 >= need) { free(out); return NULL; }
            memcpy(out + w, segStart, keepLen);
            w += keepLen;
            out[w] = 0;
        }
        cur = nameEnd;   /* 结尾引号留给下一轮原样拷贝 */
    }

    size_t tailLen = strlen(cur);
    if (w + tailLen + 1 > need) { free(out); return NULL; }
    memcpy(out + w, cur, tailLen);
    w += tailLen;
    out[w] = 0;
    return out;
}

BOOL SaveCurrentNote(void) {
    if (!g_db || !g_hEdit) return FALSE;

    /* 串台防线：编辑区内容必须确实来自 g_currentNoteId 才允许写库。
       历史事故：窗口期中自动保存把 A 笔记的编辑区内容 UPDATE 到了相邻
       记录 B。绑定不一致时一律跳过保存。 */
    if (g_currentNoteId != -1 && g_currentNoteId != g_editBoundNoteId) {
        UpdateStatusBar(L"保存已中止：编辑区内容与当前笔记不一致（已拦截串台覆盖）");
        if (!g_bSilentMode) {
            MessageBoxW(g_hMainWnd,
                        L"保存已中止：编辑区内容与当前笔记不一致，\n为防止覆盖其他笔记已拦截本次保存。",
                        L"保存失败", MB_ICONWARNING);
        }
        return FALSE;   /* 不得伪报成功，也不得清除脏标记 */
    }

    if (g_currentNoteId == -1) {
        const char *newSql =
            "INSERT INTO notes (title, content, plain_text, created, modified) "
            "VALUES ('(无标题)', '', '', CURRENT_TIMESTAMP, CURRENT_TIMESTAMP);";
        if (sqlite3_exec(g_db, newSql, NULL, NULL, NULL) != SQLITE_OK) {
            UpdateStatusBar(L"保存失败：无法创建新笔记");
            return FALSE;
        }
        g_currentNoteId = (int)sqlite3_last_insert_rowid(g_db);
        g_editBoundNoteId = g_currentNoteId;   /* 编辑区内容落成这条新笔记 */
    }

    {
        const char *checkSql = "SELECT read_only, encrypted FROM notes WHERE id = ?;";
        sqlite3_stmt *checkStmt = NULL;
        int readOnly = 0;
        int encrypted = 0;
        if (sqlite3_prepare_v2(g_db, checkSql, -1, &checkStmt, NULL) != SQLITE_OK) {
            if (checkStmt) sqlite3_finalize(checkStmt);
            UpdateStatusBar(L"保存失败：无法读取笔记状态");
            return FALSE;
        }
        sqlite3_bind_int(checkStmt, 1, g_currentNoteId);
        int stepRc = sqlite3_step(checkStmt);
        if (stepRc == SQLITE_ROW) {
            readOnly = sqlite3_column_int(checkStmt, 0);
            encrypted = sqlite3_column_int(checkStmt, 1);
        }
        sqlite3_finalize(checkStmt);
        /* 查询失败（数据库忙/损坏/行不存在）时必须阻断写库，
           否则会绕过只读与加密保护，误覆盖受保护笔记。 */
        if (stepRc != SQLITE_ROW) {
            UpdateStatusBar(L"保存失败：无法读取笔记状态");
            return FALSE;
        }
        if (readOnly) {
            if (!g_bSilentMode) MessageBoxW(g_hMainWnd, L"当前笔记为只读状态，无法保存。", L"提示", MB_ICONINFORMATION);
            return FALSE;
        }
        if (encrypted) {
            if (!g_bSilentMode) MessageBoxW(g_hMainWnd, L"当前笔记已加密，无需保存。", L"提示", MB_ICONINFORMATION);
            return FALSE;
        }
    }

    BOOL ret = FALSE;
    BOOL txnActive = FALSE;
    WCHAR *wtext = NULL;
    char *titleUTF8 = NULL;
    char *plainTextUTF8 = NULL;
    char *rtfContent = NULL;
    char *tagUTF8 = NULL;
    sqlite3_stmt *stmt = NULL;
    RtfOutBuffer out = {0};
    WCHAR **attachNames = NULL;   /* 提前声明：前面的 goto cleanup 会跳过赋值 */
    int attachCount = 0;

    int len = GetWindowTextLengthW(g_hEdit);
    wtext = (WCHAR*)calloc((size_t)len + 1, sizeof(WCHAR));
    if (!wtext) {
        UpdateStatusBar(L"保存失败：内存不足");
        goto cleanup;
    }
    GetWindowTextW(g_hEdit, wtext, len + 1);

    /* 附件域的显示名要在剥离域指令**之前**取（域指令文本此时还在文本流里）。
       取不到或结构异常就整体放弃同步，保存照常进行。 */
    attachCount = CollectAttachmentDisplayNames(wtext, &attachNames);
    if (attachCount < 0) {
        attachNames = NULL;
        attachCount = 0;
    }

    // 内部链接的域指令文本不进入标题/纯文本（仅保留在 RTF content 中）
    StripHyperlinkFieldText(wtext);

    WCHAR wtitle[256] = L"(无标题)";
    {
        WCHAR *p = wtext;
        while (*p && *p != L'\r' && *p != L'\n') p++;
        int titleLen = (int)(p - wtext);
        if (titleLen > 0) {
            int copyLen = titleLen < 255 ? titleLen : 255;
            wcsncpy(wtitle, wtext, copyLen);
            wtitle[copyLen] = 0;
            WCHAR *trimmed = wtitle;
            while (*trimmed == L' ' || *trimmed == L'\t') trimmed++;
            if (trimmed != wtitle) {
                memmove(wtitle, trimmed, (wcslen(trimmed) + 1) * sizeof(WCHAR));
            }
            int l = (int)wcslen(wtitle);
            while (l > 0 && (wtitle[l - 1] == L' ' || wtitle[l - 1] == L'\t')) {
                wtitle[--l] = 0;
            }
            if (wtitle[0] == 0) wcscpy(wtitle, L"(无标题)");
        }
    }

    titleUTF8 = WideToUTF8(wtitle);
    plainTextUTF8 = WideToUTF8(wtext);
    if (!titleUTF8 || !plainTextUTF8) {
        UpdateStatusBar(L"保存失败：文本编码失败");
        goto cleanup;
    }

    out.cap = 65536;
    out.data = (char*)malloc(out.cap);
    if (!out.data) {
        UpdateStatusBar(L"保存失败：内存不足");
        goto cleanup;
    }
    out.data[0] = 0;

    {
        EDITSTREAM es = {0};
        es.dwCookie = (DWORD_PTR)&out;
        es.pfnCallback = EditStreamOutCallback;
        SendMessage(g_hEdit, EM_STREAMOUT, SF_RTF, (LPARAM)&es);

        if (out.failed || es.dwError != 0 || out.len == 0) {
            /* 超出导出上限时绝不能退回纯文本保存：那会静默抹掉图片与格式 */
            if (out.overflow) {
                UpdateStatusBar(L"保存失败：笔记内容过大，已中止以防丢失格式");
                if (!g_bSilentMode) {
                    MessageBoxW(g_hMainWnd,
                        L"笔记内容超过 64MB 导出上限，为避免丢失图片和格式已中止保存。\n请拆分笔记或删减图片后重试。",
                        L"内容过大", MB_ICONWARNING);
                }
                goto cleanup;
            }
            rtfContent = ConvertPlainToRtf(plainTextUTF8);
        } else {
            rtfContent = _strdup(out.data);
        }
    }

    if (!rtfContent) {
        UpdateStatusBar(L"保存失败：无法导出编辑内容");
        goto cleanup;
    }

    /* 把附件域指令里的文件名改写为显示名，保证"显示的文件名"与
       "数据库里记录的文件名"始终一致。同步失败时保留原 RTF，绝不产出半截内容。 */
    if (attachCount > 0) {
        char *synced = SyncAttachmentFieldNamesInRtf(rtfContent, attachNames, attachCount);
        if (synced) {
            free(rtfContent);
            rtfContent = synced;
        }
    }

    /* 【已撤销】原此处的 DPI 反归一化(v27 实验)：
       twips 本就是物理单位，RichEdit 按 DPI 放大是正确的；归一化会把图片
       物理尺寸改小一半，属负收益。故 Win8+ 路径的字节与基线版本完全一致。 */

    /* Win7 兼容：控件内部的 WMF 是未压缩位图（膨胀约 12 倍），入库前转回
       紧凑的 \pngblip。仅 Win7 需要——Win8+ 走原生路径，导出/入库内容与
       基线版本完全一致，不做任何格式转换。 */
    if (RichEditNeedsImageCompat()) {
        char *shrunk = CompatRtfBlipsToPng(rtfContent);
        if (shrunk) {
            free(rtfContent);
            rtfContent = shrunk;
        }
    }

    {
        size_t imageBytes = 0;
        if (RtfContainsOversizedImage(rtfContent, MAX_PASTE_IMAGE_BYTES, &imageBytes)) {
            WCHAR msg[256];
            wsprintfW(msg, L"当前笔记中包含超过 %d KB 的图片（约 %u 字节）。\n请删除或压缩该图片后再保存。",
                      MAX_PASTE_IMAGE_BYTES / 1024, (UINT)imageBytes);
            if (!g_bSilentMode) MessageBoxW(g_hMainWnd, msg, L"图片过大，无法保存", MB_ICONWARNING);
            UpdateStatusBar(L"保存失败：图片过大，请删除后再保存");
            goto cleanup;
        }
    }

    if (sqlite3_exec(g_db, "BEGIN TRANSACTION;", NULL, NULL, NULL) == SQLITE_OK) {
        txnActive = TRUE;
    } else {
        UpdateStatusBar(L"保存失败：无法开启数据库事务");
        goto cleanup;
    }

    const char *sql =
        "UPDATE notes SET title = ?, content = ?, plain_text = ?, modified = CURRENT_TIMESTAMP "
        "WHERE id = ?;";
    if (sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        UpdateStatusBar(L"保存失败：数据库语句错误");
        goto cleanup;
    }

    sqlite3_bind_text(stmt, 1, titleUTF8, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, rtfContent, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, plainTextUTF8, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 4, g_currentNoteId);

    if (sqlite3_step(stmt) != SQLITE_DONE) {
        UpdateStatusBar(L"保存失败：数据库写入失败");
        goto cleanup;
    }
    /* 目标行已被删除（如后台清理/外部改动）时 SQLite 仍返回 SQLITE_DONE，
       但改动行数为 0。若不校验就会把用户编辑静默丢弃并清掉脏标记。 */
    if (sqlite3_changes(g_db) <= 0) {
        UpdateStatusBar(L"保存失败：当前笔记已不存在，编辑内容未丢失");
        goto cleanup;
    }

    sqlite3_finalize(stmt);
    stmt = NULL;

    WCHAR tagsStr[512] = {0};
    GetWindowTextW(g_hTagEdit, tagsStr, 512);

    const char *delSql = "DELETE FROM note_tags WHERE note_id = ?;";
    if (sqlite3_prepare_v2(g_db, delSql, -1, &stmt, NULL) != SQLITE_OK) {
        UpdateStatusBar(L"保存失败：无法更新标签关系");
        goto cleanup;
    }
    sqlite3_bind_int(stmt, 1, g_currentNoteId);
    if (sqlite3_step(stmt) != SQLITE_DONE) {
        UpdateStatusBar(L"保存失败：无法更新标签关系");
        goto cleanup;
    }
    sqlite3_finalize(stmt);
    stmt = NULL;

    if (tagsStr[0] != 0) {
        WCHAR *saveptr = NULL;
        WCHAR *token = wcstok_s(tagsStr, L",", &saveptr);
        while (token) {
            while (*token == L' ' || *token == L'\t') token++;
            if (*token) {
                WCHAR *end = token + wcslen(token) - 1;
                while (end > token && (*end == L' ' || *end == L'\t')) *end-- = 0;
            }
            if (*token == 0) {
                token = wcstok_s(NULL, L",", &saveptr);
                continue;
            }

            tagUTF8 = WideToUTF8(token);
            if (!tagUTF8) {
                UpdateStatusBar(L"保存失败：标签编码失败");
                goto cleanup;
            }

            const char *sqlTag = "INSERT OR IGNORE INTO tags (name) VALUES (?);";
            if (sqlite3_prepare_v2(g_db, sqlTag, -1, &stmt, NULL) != SQLITE_OK) {
                UpdateStatusBar(L"保存失败：无法创建标签");
                goto cleanup;
            }
            sqlite3_bind_text(stmt, 1, tagUTF8, -1, SQLITE_TRANSIENT);
            if (sqlite3_step(stmt) != SQLITE_DONE) {
                UpdateStatusBar(L"保存失败：无法创建标签");
                goto cleanup;
            }
            sqlite3_finalize(stmt);
            stmt = NULL;

            int tagId = 0;
            sqlTag = "SELECT id FROM tags WHERE name = ?;";
            if (sqlite3_prepare_v2(g_db, sqlTag, -1, &stmt, NULL) != SQLITE_OK) {
                UpdateStatusBar(L"保存失败：无法读取标签");
                goto cleanup;
            }
            sqlite3_bind_text(stmt, 1, tagUTF8, -1, SQLITE_TRANSIENT);
            if (sqlite3_step(stmt) != SQLITE_ROW) {
                UpdateStatusBar(L"保存失败：无法读取标签");
                goto cleanup;
            }
            tagId = sqlite3_column_int(stmt, 0);
            sqlite3_finalize(stmt);
            stmt = NULL;
            free(tagUTF8);
            tagUTF8 = NULL;

            if (tagId == 0) {
                UpdateStatusBar(L"保存失败：标签数据无效");
                goto cleanup;
            }

            const char *sqlRel =
                "INSERT OR IGNORE INTO note_tags (note_id, tag_id) VALUES (?, ?);";
            if (sqlite3_prepare_v2(g_db, sqlRel, -1, &stmt, NULL) != SQLITE_OK) {
                UpdateStatusBar(L"保存失败：无法关联标签");
                goto cleanup;
            }
            sqlite3_bind_int(stmt, 1, g_currentNoteId);
            sqlite3_bind_int(stmt, 2, tagId);
            if (sqlite3_step(stmt) != SQLITE_DONE) {
                UpdateStatusBar(L"保存失败：无法关联标签");
                goto cleanup;
            }
            sqlite3_finalize(stmt);
            stmt = NULL;

            token = wcstok_s(NULL, L",", &saveptr);
        }
    }

    const char *cleanSql = "DELETE FROM tags WHERE id NOT IN (SELECT DISTINCT tag_id FROM note_tags);";
    if (sqlite3_prepare_v2(g_db, cleanSql, -1, &stmt, NULL) != SQLITE_OK) {
        UpdateStatusBar(L"保存失败：无法清理未使用标签");
        goto cleanup;
    }
    if (sqlite3_step(stmt) != SQLITE_DONE) {
        UpdateStatusBar(L"保存失败：无法清理未使用标签");
        goto cleanup;
    }
    sqlite3_finalize(stmt);
    stmt = NULL;

    if (txnActive) {
        if (sqlite3_exec(g_db, "COMMIT;", NULL, NULL, NULL) != SQLITE_OK) {
            UpdateStatusBar(L"保存失败：无法提交数据库事务");
            goto cleanup;
        }
        txnActive = FALSE;
    }

    UpdateTagFilterCombo();
    if (wcscmp(wtitle, g_currentNoteTitle) != 0) {
        wcscpy(g_currentNoteTitle, wtitle);
        UpdateNoteInList(g_currentNoteId);
    }

    g_noteDirty = FALSE;
    UpdateSaveStateStatus();
    ret = TRUE;

cleanup:
    if (wtext) { 
        SecureZeroMemory(wtext, (size_t)(len + 1) * sizeof(WCHAR)); 
        free(wtext); 
    }
    if (plainTextUTF8) { 
        SecureZeroMemory(plainTextUTF8, strlen(plainTextUTF8)); 
        free(plainTextUTF8); 
    }
    if (rtfContent) { 
        SecureZeroMemory(rtfContent, strlen(rtfContent)); 
        free(rtfContent); 
    }
    if (titleUTF8) {
        SecureZeroMemory(titleUTF8, strlen(titleUTF8));
        free(titleUTF8);
    }
    if (tagUTF8) {
        SecureZeroMemory(tagUTF8, strlen(tagUTF8));
        free(tagUTF8);
    }
    free(out.data);
    FreeAttachmentDisplayNames(attachNames, attachCount);
    if (stmt) sqlite3_finalize(stmt);
    if (txnActive) {
        sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
    }
    return ret;
}

// ==================== 删除笔记内部实现 ====================
static void DeleteNoteInternal(int noteId, BOOL askConfirm) {
    if (noteId == -1) return;
    if (!EnsureCurrentNoteSaved(g_hMainWnd)) return;
    if (!IsNoteDeletable(noteId)) return;

    if (askConfirm) {
        if (MessageBoxW(g_hMainWnd, L"确定要删除该笔记吗？", L"确认",
                        MB_YESNO | MB_ICONQUESTION) != IDYES) {
            return;
        }
    }

    int currentSel   = (int)List_GetSelectedIndex();
    int totalCount   = (int)List_GetCount();
    int targetNoteId = -1;
    int savedTopIndex = List_GetTopIndex();

    if (currentSel != LB_ERR) {
        if (currentSel + 1 < totalCount) {
            targetNoteId = List_GetItemId(currentSel + 1);
        } else if (currentSel - 1 >= 0) {
            targetNoteId = List_GetItemId(currentSel - 1);
        }
    }

    const char *sql = "DELETE FROM notes WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        UpdateStatusBar(L"删除失败：数据库语句错误");
        MessageBoxW(g_hMainWnd, L"无法删除笔记：数据库语句错误。",
                    L"删除失败", MB_ICONERROR);
        return;
    }
    sqlite3_bind_int(stmt, 1, noteId);
    if (sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        UpdateStatusBar(L"删除失败：数据库写入失败");
        MessageBoxW(g_hMainWnd, L"无法删除笔记：数据库写入失败。",
                    L"删除失败", MB_ICONERROR);
        return;
    }
    sqlite3_finalize(stmt);

    WCHAR keyword[SEARCH_KEYWORD_MAX], tagFilter[128];
    GetWindowTextW(g_hSearch, keyword, SEARCH_KEYWORD_MAX);
    if (GetWindowTextLengthW(g_hTagFilter) > 0) {
        GetWindowTextW(g_hTagFilter, tagFilter, 128);
    } else {
        wcscpy(tagFilter, L"所有笔记");
    }

    g_currentNoteId = -1;
    g_currentNoteTitle[0] = 0;
    g_savedSelectedNoteId = -1;
    g_savedTopIndex = 0;
    g_editBoundNoteId = -1;   /* 已删笔记的内容在编辑区中属无主状态，禁止再入库 */

    EnsureAtLeastOneNote();
    RefreshNoteList(keyword, tagFilter);

    int count = (int)List_GetCount();
    if (count == 0) {
        SetWindowTextW(g_hSearch, L"");
        wcscpy(g_lastSearchKeyword, L"");
        CancelSearchDebounceTimer();
        UpdateTagFilterCombo();
        SendMessage(g_hTagFilter, CB_SETCURSEL, 0, 0);
        RefreshNoteList(L"", L"所有笔记");
        count = (int)List_GetCount();
    }
    if (targetNoteId != -1) {
        for (int i = 0; i < count; i++) {
            if (List_GetItemId(i) == targetNoteId) {
                List_SetSelected(i);
                if (savedTopIndex >= 0 && savedTopIndex < count) {
                    List_SetTopIndex(savedTopIndex);
                }
                LoadNoteContent(targetNoteId);
                break;
            }
        }
    } else if (count > 0) {
        List_SetSelected(0);
        int firstId = List_GetItemId(0);
        if (firstId != -1) {
            LoadNoteContent(firstId);
        }
    } else {
        SetPlainEditTextWithDefaultFormat(g_hEdit, L"");
        SetWindowTextW(g_hTagEdit, L"");
        SendMessage(g_hEdit, EM_SETREADONLY, FALSE, 0);
        SendMessage(g_hTagEdit, EM_SETREADONLY, TRUE, 0);
        EnableWindow(g_hTagEdit, FALSE);
    }

    UpdateStatusBar(L"已删除");
}

void DeleteNote(void) {
    DeleteNoteInternal(g_currentNoteId, FALSE);
}

void DeleteNoteById(int noteId) {
    DeleteNoteInternal(noteId, TRUE);
}

void MarkNote(int noteId) {
    if (IsNoteReadOnly(noteId)) {
        MessageBoxW(g_hMainWnd, L"该笔记为只读状态，无法置顶/取消置顶。",
                    L"提示", MB_ICONINFORMATION);
        UpdateStatusBar(L"置顶失败：笔记为只读");
        return;
    }

    if (!EnsureCurrentNoteSaved(g_hMainWnd)) return;
    
    const char *sql = "UPDATE notes SET marked = CASE WHEN marked = 1 THEN 0 ELSE 1 END WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        UpdateStatusBar(L"置顶失败：数据库语句错误");
        return;
    }
    sqlite3_bind_int(stmt, 1, noteId);
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        UpdateStatusBar(L"置顶失败：数据库写入失败");
        return;
    }
    
    g_savedSelectedNoteId = noteId;
    g_savedTopIndex = List_GetTopIndex();
    
    WCHAR keyword[SEARCH_KEYWORD_MAX], tagFilter[128];
    GetWindowTextW(g_hSearch, keyword, SEARCH_KEYWORD_MAX);
    if (GetWindowTextLengthW(g_hTagFilter) > 0) {
        GetWindowTextW(g_hTagFilter, tagFilter, 128);
    } else {
        wcscpy(tagFilter, L"所有笔记");
    }

    RefreshNoteList(keyword, tagFilter);
    
    if (g_currentNoteId != -1) {
        int count = List_GetCount();
        BOOL stillThere = FALSE;
        for (int i = 0; i < count; i++) {
            if (List_GetItemId(i) == g_currentNoteId) {
                List_SetSelected(i);
                stillThere = TRUE;
                break;
            }
        }
        if (!stillThere) {
            g_currentNoteId = -1;
            g_editBoundNoteId = -1;   /* 编辑区已清空，同步解除绑定 */
            g_currentNoteTitle[0] = 0;
            g_noteDirty = FALSE;
            SetPlainEditTextWithDefaultFormat(g_hEdit, L"");
            SetWindowTextW(g_hTagEdit, L"");   /* 同步清空残留标签，避免串台 */
            UpdateSaveStateStatus();
        }
    }
    
    SetTimer(g_hMainWnd, IDT_REFRESH_MARK, 50, NULL);
}

// ==================== 标签过滤器更新 ====================
void UpdateTagFilterCombo(void) {
    if (!g_db) {
        SendMessage(g_hTagFilter, CB_RESETCONTENT, 0, 0);
        SendMessageW(g_hTagFilter, CB_ADDSTRING, 0, (LPARAM)L"所有笔记");
        return;
    }

    WCHAR currentFilter[128];
    if (GetWindowTextLengthW(g_hTagFilter) > 0) {
        GetWindowTextW(g_hTagFilter, currentFilter, 128);
    } else {
        currentFilter[0] = 0;
    }

    SendMessage(g_hTagFilter, CB_RESETCONTENT, 0, 0);
    SendMessageW(g_hTagFilter, CB_ADDSTRING, 0, (LPARAM)L"所有笔记");

    const char *sql = "SELECT name FROM tags ORDER BY name;";
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
    if (rc == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const char *name = (const char*)sqlite3_column_text(stmt, 0);
            WCHAR wname[128] = {0};
            if (name) UTF8ToWide(name, wname, 128);
            SendMessageW(g_hTagFilter, CB_ADDSTRING, 0, (LPARAM)wname);
        }
        sqlite3_finalize(stmt);
    }

    int count = SendMessage(g_hTagFilter, CB_GETCOUNT, 0, 0);
    for (int i = 0; i < count; i++) {
        WCHAR buf[128];
        int textLen = (int)SendMessageW(g_hTagFilter, CB_GETLBTEXTLEN, i, 0);
        if (textLen != CB_ERR && textLen < 128) {
            SendMessageW(g_hTagFilter, CB_GETLBTEXT, i, (LPARAM)buf);
        } else {
            continue;
        }
        if (wcscmp(buf, currentFilter) == 0) {
            SendMessage(g_hTagFilter, CB_SETCURSEL, i, 0);
            break;
        }
    }
    if (SendMessage(g_hTagFilter, CB_GETCURSEL, 0, 0) == CB_ERR && count > 0) {
        SendMessage(g_hTagFilter, CB_SETCURSEL, 0, 0);
    }
}

/* =====================================================================
 * 关于对话框 —— 只显示品牌信息（版本号、简介、F1 指引、版权）。
 * 运行环境与图片诊断已全部移出；排查时直接看 F1 帮助或源码注释。
 * ===================================================================== */

void ShowAboutDialog(HWND hwnd) {
    WCHAR body[1024];
    wsprintfW(body,
        L"SnowLite 轻雪笔记  V1.0\n\n"
        L"────────────────────────────\n\n"
        L" 轻量笔记和文档管理工具\n"
        L" 不联网，只联心\n\n"
        L" 按 F1 查看完整使用指南\n"
        L"────────────────────────────\n"
        L"© 2026  自由传播 · 随意使用");

    MessageBoxW(hwnd, body, L"关于 SnowLite", MB_OK | MB_ICONINFORMATION);
}

void ShowHelpTips(HWND hwnd) {
    /* 图片上限用运行时拼接，避免以后调整 MAX_PASTE_IMAGE_BYTES 时漏改这里的文案 */
    WCHAR imgLimitLine[128];
    wsprintfW(imgLimitLine,
        L"【其他】自动保存(3分钟) · 每张图片<%dKB\n",
        MAX_PASTE_IMAGE_BYTES / 1024);

    WCHAR helpText[4096];
    wsprintfW(helpText,
        L"SnowLite 使用指南\n"
        L"────────────────────\n\n"
        L"【快捷键】\n"
        L"  Ctrl+N  新建  Ctrl+S  保存  Ctrl+Del  删除\n"
        L"  Ctrl+A  全选  Ctrl+C/V/X  复制/粘贴/剪切\n"
        L"  Ctrl+B  加粗/取消加粗\n"
        L"  Ctrl+Alt+F  字体对话框  Ctrl+Shift+C  文字颜色\n"
        L"  Ctrl+Shift+H  高亮底色  Ctrl+Shift+P/D  上标/下标\n"
        L"  Ctrl+Shift+L  项目符号  Ctrl+;  插入日期\n"
        L"  Ctrl+7/8  向上/向下查找  F1  本帮助\n\n"
        L"【表格】编辑区右键 或 主菜单“表格”：\n"
        L"  插入表格(选行×列) · 插入行(下方) · 删除行\n"
        L"  插入列(右侧) · 删除列\n"
        L"  ※ 增删行列前，请先把光标点进表格内\n\n"
        L"【搜索】Aa、A/a、T切换：不区分/区分大小写/仅标题\n"
        L"【标签】逗号分隔 · 下拉框按Del删除\n"
        L"【状态】*置顶  !加密  ·只读\n"
        L"【内部链接】\n"
        L"  [笔记标题]  标题存在时显示为黑红色，双击跳转到该笔记\n"
        L"  选中文字右键「建立内部链接」生成蓝色链接，单击跳转\n"
        L"  Alt+← 返回上一笔记\n"
        L"【文件】拖放/菜单插入 · 单击\x00BB 文件名打开/右键另存\n"
        L"【导入导出】\n"
        L"  XML：完整备份与迁移，保留字体格式、\n"
        L"        表格、加密状态和标签，可原样还原\n"
        L"  CSV：纯文本交换，供 Excel 等工具编辑；\n"
        L"        不含格式；同标题笔记导入时自动合并\n"
        L"%s"
        L"────────────────────\n"
        L"轻雪笔记 · 记着就好",
        imgLimitLine);

    MessageBoxW(hwnd, helpText, L"SnowLite 使用指南 (F1)", MB_OK | MB_ICONINFORMATION);
}

// ==================== 列项符号（带缩进） ====================
void ApplyBulletList(HWND hEdit) {
    if (!hEdit) return;

    /* 记录原始选区；无选区时改为自动作用于光标所在的当前行 */
    CHARRANGE cr = {0, 0};
    SendMessage(hEdit, EM_EXGETSEL, 0, (LPARAM)&cr);
    BOOL hadSelection = (cr.cpMin != cr.cpMax);
    long saveCaret = cr.cpMin;

    if (!hadSelection) {
        /* 选中当前行整段，便于为该行加/去项目符号 */
        long line = (long)SendMessage(hEdit, EM_EXLINEFROMCHAR, 0, (LPARAM)cr.cpMin);
        long lineStart = (long)SendMessage(hEdit, EM_LINEINDEX, (WPARAM)line, 0);
        long lineLen = (long)SendMessage(hEdit, EM_LINELENGTH, (WPARAM)lineStart, 0);
        cr.cpMin = lineStart;
        cr.cpMax = lineStart + lineLen;
        SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&cr);
    }

    /* 读取当前段落格式：已是项目符号则取消，否则添加 */
    PARAFORMAT2 pf = {0};
    pf.cbSize = sizeof(pf);
    SendMessage(hEdit, EM_GETPARAFORMAT, SCF_SELECTION, (LPARAM)&pf);

    pf.dwMask = PFM_NUMBERING | PFM_STARTINDENT | PFM_OFFSET;
    BOOL willAdd = (pf.wNumbering != PFN_BULLET);
    if (willAdd) {
        pf.wNumbering = PFN_BULLET;
        pf.dxStartIndent = 720;
        pf.dxOffset = 360;
    } else {
        pf.wNumbering = 0;
        pf.dxStartIndent = 0;
        pf.dxOffset = 0;
    }

    if (SendMessage(hEdit, EM_SETPARAFORMAT, 0, (LPARAM)&pf)) {
        MarkCurrentNoteDirty();
        UpdateStatusBar(willAdd ? L"已添加项目符号" : L"已取消项目符号");
    } else {
        UpdateStatusBar(L"无法应用列项格式");
    }

    /* 无选区时恢复光标到原位，避免留下整行选区影响后续输入 */
    if (!hadSelection) {
        CHARRANGE caret = {saveCaret, saveCaret};
        SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&caret);
    }
    SetFocus(hEdit);
}

// ==================== 待办事项功能 ====================
// 实现原则：所有"探测"操作（判断行首是否待办前缀、读取指定字符）一律
// 使用 EM_GETTEXTRANGE 纯读取，绝不通过移动选区（EM_EXSETSEL）来取文本。
// 旧实现曾在每次 WM_LBUTTONDOWN 探测中移动选区两次，干扰了 msftedit
// 控件自身的命中测试与布局缓存，高 DPI 滚动后导致点击定位大幅偏差。
// 仅当确认点击落在待办前缀区域、或用户显式执行待办命令后，才执行
// 带副作用的编辑操作（此时点击已被拦截，控件不再处理本次消息）。

// 纯读取指定区间的文本：不改变选区、不触发布局状态变更
static int GetTextRangeSafe(HWND hEdit, long start, int len, WCHAR *buf) {
    if (!buf) return 0;
    buf[0] = 0;
    if (!hEdit || start < 0 || len <= 0) return 0;
    TEXTRANGEW tr;
    tr.chrg.cpMin = start;
    tr.chrg.cpMax = start + len;
    tr.lpstrText = buf;
    LRESULT copied = SendMessageW(hEdit, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
    if (copied < 0) copied = 0;
    if (copied > len) copied = len;
    buf[copied] = 0;
    return (int)copied;
}

// 纯读取指定位置的字符（不改变选区）
static WCHAR GetCharAtPos(HWND hEdit, int pos) {
    if (pos < 0) return 0;
    WCHAR buf[2];
    if (GetTextRangeSafe(hEdit, pos, 1, buf) < 1) return 0;
    return buf[0];
}

// 检查行首是否为待办前缀（8空格 + ☐/☑ + 2空格），outBox 返回方框字符
static BOOL IsTodoLinePrefix(HWND hEdit, long lineStart, WCHAR *outBox) {
    if (lineStart < 0) return FALSE;
    WCHAR buf[TODO_PREFIX_LEN + 1];
    if (GetTextRangeSafe(hEdit, lineStart, TODO_PREFIX_LEN, buf) < TODO_PREFIX_LEN) return FALSE;
    for (int i = 0; i < TODO_INDENT; i++) {
        if (buf[i] != L' ') return FALSE;
    }
    if (buf[TODO_INDENT] != TODO_BOX_EMPTY && buf[TODO_INDENT] != TODO_BOX_CHECKED) return FALSE;
    for (int i = TODO_INDENT + 1; i < TODO_PREFIX_LEN; i++) {
        if (buf[i] != L' ') return FALSE;
    }
    if (outBox) *outBox = buf[TODO_INDENT];
    return TRUE;
}

// 在行首插入待办前缀 "        ☐  "（8空格+☐+2空格），前缀蓝色
static void AddTodoPrefix(HWND hEdit, long lineStart) {
    CHARRANGE ins = {lineStart, lineStart};
    SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&ins);
    SendMessageW(hEdit, EM_REPLACESEL, TRUE, (LPARAM)L"        \x2610  ");

    // 前缀整体：蓝色、无删除线
    CHARRANGE fmt = {lineStart, lineStart + TODO_PREFIX_LEN};
    SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&fmt);
    CHARFORMAT2 cf = {0};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_STRIKEOUT | CFM_COLOR;
    cf.dwEffects = 0;
    cf.crTextColor = TODO_COLOR_BLUE;
    SendMessage(hEdit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);

    // 方框字符单独设固定字号+Segoe UI Symbol，确保☐和☑大小一致
    CHARRANGE boxFmt = {lineStart + TODO_INDENT, lineStart + TODO_INDENT + 1};
    SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&boxFmt);
    CHARFORMAT2 cfBox = {0};
    cfBox.cbSize = sizeof(cfBox);
    cfBox.dwMask = CFM_SIZE | CFM_FACE;
    cfBox.yHeight = DEFAULT_EDIT_FONT_TWIPS;
    strncpy(cfBox.szFaceName, "Segoe UI Symbol", LF_FACESIZE - 1);
    SendMessage(hEdit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cfBox);
}

// 移除行首待办前缀（含清除颜色和删除线）
static void RemoveTodoPrefix(HWND hEdit, long lineStart, long lineLen) {
    WCHAR boxChar = 0;
    if (!IsTodoLinePrefix(hEdit, lineStart, &boxChar)) return;

    if (lineLen > TODO_PREFIX_LEN) {
        CHARRANGE fmt = {lineStart + TODO_PREFIX_LEN, lineStart + lineLen};
        SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&fmt);
        CHARFORMAT2 cf = {0};
        cf.cbSize = sizeof(cf);
        cf.dwMask = CFM_STRIKEOUT | CFM_COLOR;
        cf.dwEffects = 0;
        cf.crTextColor = 0;
        SendMessage(hEdit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
    }

    CHARRANGE del = {lineStart, lineStart + TODO_PREFIX_LEN};
    SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&del);
    SendMessageW(hEdit, EM_REPLACESEL, TRUE, (LPARAM)L"");
}

// 右键菜单 / 主菜单：插入或取消待办格式（类似项目符号的切换逻辑）
void InsertTodoItem(HWND hEdit) {
    if (!hEdit) return;

    CHARRANGE cr = {0, 0};
    SendMessage(hEdit, EM_EXGETSEL, 0, (LPARAM)&cr);
    BOOL hadSelection = (cr.cpMin != cr.cpMax);
    long saveCaret = cr.cpMin;

    long selStart = (cr.cpMin < cr.cpMax) ? cr.cpMin : cr.cpMax;
    long selEnd = (cr.cpMin < cr.cpMax) ? cr.cpMax : cr.cpMin;

    if (!hadSelection) {
        long line = SendMessage(hEdit, EM_EXLINEFROMCHAR, 0, selStart);
        long lineStart = SendMessage(hEdit, EM_LINEINDEX, line, 0);
        long lineLen = SendMessage(hEdit, EM_LINELENGTH, lineStart, 0);

        if (IsTodoLinePrefix(hEdit, lineStart, NULL)) {
            RemoveTodoPrefix(hEdit, lineStart, lineLen);
            UpdateStatusBar(L"已取消待办格式");
        } else {
            AddTodoPrefix(hEdit, lineStart);
            saveCaret = lineStart + TODO_PREFIX_LEN;
            UpdateStatusBar(L"已添加待办事项");
        }
    } else {
        long firstLine = SendMessage(hEdit, EM_EXLINEFROMCHAR, 0, selStart);
        long lastLine = SendMessage(hEdit, EM_EXLINEFROMCHAR, 0, selEnd);
        long firstLineStart = SendMessage(hEdit, EM_LINEINDEX, firstLine, 0);
        BOOL alreadyTodo = IsTodoLinePrefix(hEdit, firstLineStart, NULL);

        for (long li = lastLine; li >= firstLine; li--) {
            long lineStart = SendMessage(hEdit, EM_LINEINDEX, li, 0);
            if (lineStart < 0) continue;
            long lineLen = SendMessage(hEdit, EM_LINELENGTH, lineStart, 0);

            if (alreadyTodo) {
                RemoveTodoPrefix(hEdit, lineStart, lineLen);
            } else if (!IsTodoLinePrefix(hEdit, lineStart, NULL)) {
                AddTodoPrefix(hEdit, lineStart);
            }
        }
        UpdateStatusBar(alreadyTodo ? L"已取消待办格式" : L"已添加待办事项");
    }

    if (!hadSelection) {
        CHARRANGE caret = {saveCaret, saveCaret};
        SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&caret);
    }
    MarkCurrentNoteDirty();
    SetFocus(hEdit);
}

// 点击方框切换完成/未完成状态（charPos 为☐字符的确切位置）
// 仅在点击已被确认落在待办前缀区域后调用，此后本次点击被拦截不再透传
static void ToggleTodoCheckbox(HWND hEdit, int charPos) {
    WCHAR ch = GetCharAtPos(hEdit, charPos);
    if (ch != TODO_BOX_EMPTY && ch != TODO_BOX_CHECKED) return;

    long line = SendMessage(hEdit, EM_EXLINEFROMCHAR, 0, charPos);
    long lineStart = SendMessage(hEdit, EM_LINEINDEX, line, 0);
    long lineLen = SendMessage(hEdit, EM_LINELENGTH, lineStart, 0);
    long lineEnd = lineStart + lineLen;
    int contentStart = lineStart + TODO_PREFIX_LEN;
    if (contentStart > lineEnd) contentStart = lineEnd;

    CHARRANGE replace = {charPos, charPos + 1};
    SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&replace);

    if (ch == TODO_BOX_EMPTY) {
        SendMessageW(hEdit, EM_REPLACESEL, TRUE, (LPARAM)L"\x2611");
    } else {
        SendMessageW(hEdit, EM_REPLACESEL, TRUE, (LPARAM)L"\x2610");
    }

    // 方框字符：完成时红色，未完成时蓝色；固定字号+统一字体确保☐和☑大小一致
    CHARRANGE boxFmt = {charPos, charPos + 1};
    SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&boxFmt);
    CHARFORMAT2 cfBox = {0};
    cfBox.cbSize = sizeof(cfBox);
    cfBox.dwMask = CFM_STRIKEOUT | CFM_COLOR | CFM_SIZE | CFM_FACE;
    cfBox.dwEffects = 0;
    cfBox.crTextColor = (ch == TODO_BOX_EMPTY) ? TODO_COLOR_DKRED : TODO_COLOR_BLUE;
    cfBox.yHeight = DEFAULT_EDIT_FONT_TWIPS;
    strncpy(cfBox.szFaceName, "Segoe UI Symbol", LF_FACESIZE - 1);
    SendMessage(hEdit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cfBox);

    // 内容部分：完成时深红色+删除线，未完成时蓝色+无删除线
    if (contentStart < lineEnd) {
        CHARRANGE fmt = {contentStart, lineEnd};
        SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&fmt);
        CHARFORMAT2 cf = {0};
        cf.cbSize = sizeof(cf);
        cf.dwMask = CFM_STRIKEOUT | CFM_COLOR;
        if (ch == TODO_BOX_EMPTY) {
            cf.dwEffects = CFE_STRIKEOUT;
            cf.crTextColor = TODO_COLOR_DKRED;
        } else {
            cf.dwEffects = 0;
            cf.crTextColor = TODO_COLOR_BLUE;
        }
        SendMessage(hEdit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
    }

    UpdateStatusBar(ch == TODO_BOX_EMPTY ? L"已标记为完成" : L"已标记为未完成");

    CHARRANGE caret = {contentStart, contentStart};
    SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&caret);
    SetFocus(hEdit);
    MarkCurrentNoteDirty();
}

// Enter 自动续接：在待办行回车时自动插入下一个 ☐
// 探测为纯读取；未命中（普通行回车）时选区未被触碰，控件正常处理
static BOOL HandleTodoEnter(HWND hEdit) {
    int caret = GetCaretPosRich(hEdit);
    long line = SendMessage(hEdit, EM_EXLINEFROMCHAR, 0, caret);
    long lineStart = SendMessage(hEdit, EM_LINEINDEX, line, 0);
    long lineLen = SendMessage(hEdit, EM_LINELENGTH, lineStart, 0);
    long lineEnd = lineStart + lineLen;

    if (caret < lineEnd) return FALSE;

    WCHAR boxChar = 0;
    if (!IsTodoLinePrefix(hEdit, lineStart, &boxChar)) return FALSE;

    if (lineLen <= TODO_PREFIX_LEN) {
        CHARRANGE del = {lineStart, lineStart + TODO_PREFIX_LEN};
        SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&del);
        SendMessageW(hEdit, EM_REPLACESEL, TRUE, (LPARAM)L"");
        return FALSE;
    }

    SendMessageW(hEdit, EM_REPLACESEL, TRUE, (LPARAM)L"\r\n        \x2610  ");

    // EM_REPLACESEL 后光标落在插入文本末尾，回推新行起点（不依赖换行符行归属）
    CHARRANGE after;
    SendMessage(hEdit, EM_EXGETSEL, 0, (LPARAM)&after);
    long newLineStart = after.cpMin - TODO_PREFIX_LEN;

    // 前缀整体：蓝色
    CHARRANGE fmt = {newLineStart, newLineStart + TODO_PREFIX_LEN};
    SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&fmt);
    CHARFORMAT2 cf = {0};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_STRIKEOUT | CFM_COLOR;
    cf.dwEffects = 0;
    cf.crTextColor = TODO_COLOR_BLUE;
    SendMessage(hEdit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);

    // 方框字符单独设固定字号+字体
    CHARRANGE boxFmt = {newLineStart + TODO_INDENT, newLineStart + TODO_INDENT + 1};
    SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&boxFmt);
    CHARFORMAT2 cfBox = {0};
    cfBox.cbSize = sizeof(cfBox);
    cfBox.dwMask = CFM_SIZE | CFM_FACE;
    cfBox.yHeight = DEFAULT_EDIT_FONT_TWIPS;
    strncpy(cfBox.szFaceName, "Segoe UI Symbol", LF_FACESIZE - 1);
    SendMessage(hEdit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cfBox);

    CHARRANGE newCaret = {newLineStart + TODO_PREFIX_LEN, newLineStart + TODO_PREFIX_LEN};
    SendMessage(hEdit, EM_EXSETSEL, 0, (LPARAM)&newCaret);

    MarkCurrentNoteDirty();
    return TRUE;
}

// ==================== WndProc（主窗口消息处理） ====================
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            HINSTANCE hInst = (HINSTANCE)GetWindowLongPtr(hwnd, GWLP_HINSTANCE);
            HICON hIconBig = LoadIcon(hInst, MAKEINTRESOURCE(1));
            HICON hIconSmall = LoadIcon(hInst, MAKEINTRESOURCE(1));
            if (hIconBig) SendMessage(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hIconBig);
            if (hIconSmall) SendMessage(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hIconSmall);

            HDC hdc = GetDC(hwnd);
            int editDpiY = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
            if (hdc) ReleaseDC(hwnd, hdc);
            if (editDpiY < 10 || editDpiY > 960) editDpiY = 96;
            int editFontHeight =
                -MulDiv(DEFAULT_EDIT_FONT_POINTS, editDpiY, 72);

            g_hFontMain = CreateFontW(DPIS(20), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                    DEFAULT_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei");
            g_hFontEdit = CreateFontW(editFontHeight, 0, 0, 0, FW_NORMAL,
                                    FALSE, FALSE, FALSE,
                                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                    DEFAULT_QUALITY, DEFAULT_PITCH,
                                    DEFAULT_EDIT_FONT_FACE_W);

            int leftMargin = DPIS(10), topMargin = DPIS(10);
            int searchWidth = DPIS(150), tagFilterWidth = DPIS(150);
            int dbSelectWidth = DPIS(150);
            int listLeft = DPIS(10), listWidth = DPIS(240);
            int statusHeight = DPIS(22);
            int topBarH = DPIS(24), labelH = DPIS(20);
            int listTop = DPIS(45), initBodyH = DPIS(400);
            
            g_hSearchLabel = CreateWindowW(L"STATIC", L"搜索:", WS_CHILD | WS_VISIBLE,
                                        leftMargin, topMargin + DPIS(3), DPIS(45), labelH, hwnd, NULL, NULL, NULL);
            g_hSearch = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | ES_WANTRETURN,
                                        leftMargin + DPIS(45), topMargin, searchWidth, topBarH, hwnd, (HMENU)ID_SEARCH, NULL, NULL);
            SetWindowSubclass(g_hSearch, SearchSubclassProc, 2, 0);

            g_hSearchButton = CreateWindowW(L"BUTTON", L"»", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                            DPIS(210), topMargin, DPIS(40), topBarH,
                                            hwnd, (HMENU)ID_SEARCH_BUTTON, NULL, NULL);
            SendMessage(g_hSearchButton, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);

            g_hCaseButton = CreateWindowW(L"BUTTON", L"Aa", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                        DPIS(260), topMargin, DPIS(35), topBarH,
                                        hwnd, (HMENU)ID_CASE_BUTTON, NULL, NULL);
            SendMessage(g_hCaseButton, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);

            g_hTagFilterLabel = CreateWindowW(L"STATIC", L"筛选标签:", WS_CHILD | WS_VISIBLE,
                                            DPIS(260 + 35 + 10), topMargin + DPIS(3), DPIS(75), labelH, 
                                            hwnd, NULL, NULL, NULL);
            g_hTagFilter = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_BORDER | WS_VSCROLL,
                                        DPIS(260 + 35 + 10 + 75), topMargin, tagFilterWidth, DPIS(200), 
                                        hwnd, (HMENU)ID_TAG_FILTER, NULL, NULL);
            SetWindowSubclass(g_hTagFilter, TagFilterSubclassProc, 3, 0);

            g_hDbSelectLabel = CreateWindowW(L"STATIC", L"数据库:", WS_CHILD | WS_VISIBLE,
                                            DPIS(260 + 35 + 10 + 75) + tagFilterWidth + DPIS(10), 
                                            topMargin + DPIS(3), DPIS(55), labelH, hwnd, NULL, NULL, NULL);
            g_hDbSelect = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_BORDER | WS_VSCROLL,
                                        DPIS(260 + 35 + 10 + 75) + tagFilterWidth + DPIS(10 + 55), 
                                        topMargin, dbSelectWidth, DPIS(200), hwnd, (HMENU)ID_DB_SELECT, NULL, NULL);

            g_hList = CreateWindowExW(0, L"SysListView32", NULL,
                                    WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL |
                                    LVS_REPORT | LVS_OWNERDATA |
                                    LVS_NOCOLUMNHEADER | LVS_SHOWSELALWAYS,
                                    listLeft, listTop, listWidth, initBodyH, hwnd, (HMENU)ID_LIST, NULL, NULL);
            SetWindowSubclass(g_hList, ListSubclassProc, 4, 0);
            ListView_SetExtendedListViewStyle(g_hList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
            {
                LVCOLUMNW lvc = {0};
                lvc.mask = LVCF_FMT | LVCF_WIDTH;
                lvc.fmt = LVCFMT_LEFT;
                lvc.cx = listWidth - DPIS(22);
                SendMessageW(g_hList, LVM_INSERTCOLUMNW, 0, (LPARAM)&lvc);
            }

            int editLeft = listLeft + listWidth + DPIS(10);
            int editWidth = DPIS(700);
            
            g_hEdit = CreateWindowExW(0, MSFTEDIT_CLASS, NULL,
                                    WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE |
                                    ES_AUTOVSCROLL | WS_VSCROLL | ES_WANTRETURN,
                                    editLeft, listTop, editWidth, initBodyH,
                                    hwnd, (HMENU)ID_EDIT, NULL, NULL);

            if (!g_hEdit) {
                g_hEdit = CreateWindowExW(0, L"RichEdit20W", NULL,
                                        WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE |
                                        ES_AUTOVSCROLL | WS_VSCROLL | ES_WANTRETURN,
                                        editLeft, listTop, editWidth, initBodyH,
                                        hwnd, (HMENU)ID_EDIT, NULL, NULL);
            }
            
            if (g_hEdit) {
                SendMessage(g_hEdit, EM_SETEVENTMASK, 0, ENM_CHANGE | ENM_LINK);
            }

            /* Win7 图片兼容：给编辑窗装最小 OLE 回调，RichEdit 才会真正持有
               \wmetafile8 图片对象，否则图片静默丢弃。仅在旧版 RichEdit 上装
               （装回调会接管右键菜单，由 EditSubclassProc 补发，Win10 不受影响）。 */
            if (g_hEdit && RichEditNeedsImageCompat()) {
                InstallRichEditOleCallback(g_hEdit);
            }
            
            if (!g_hEdit) {
                g_hEdit = CreateWindowExW(0, L"EDIT", NULL, 
                                        WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE |
                                        ES_AUTOVSCROLL | WS_VSCROLL | ES_WANTRETURN,
                                        editLeft, listTop, editWidth, initBodyH, 
                                        hwnd, (HMENU)ID_EDIT, NULL, NULL);
            }
            if (!g_hEdit) {
                MessageBoxW(hwnd, L"无法创建编辑控件。",
                            L"启动失败", MB_ICONERROR);
                return -1;
            }
            
            SetWindowTheme(g_hEdit, L"", L""); 
            SendMessage(g_hEdit, EM_EXLIMITTEXT, 0, (LPARAM)0x40000000);

            int tagEditTop = listTop + initBodyH + DPIS(5);
            g_hTagEditLabel = CreateWindowW(L"STATIC", L"给本文加标签(用,分隔):", WS_CHILD | WS_VISIBLE,
                                        editLeft, tagEditTop, DPIS(160), labelH, hwnd, NULL, NULL, NULL);
            g_hTagEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                                        editLeft + DPIS(160), tagEditTop - DPIS(2), DPIS(490), topBarH, hwnd, (HMENU)ID_TAG_EDIT, NULL, NULL);

            g_hStatusBar = CreateWindowW(STATUSCLASSNAMEW, NULL,
                                        WS_CHILD | WS_VISIBLE,
                                        0, 0, 0, statusHeight,
                                        hwnd, (HMENU)ID_STATUSBAR, NULL, NULL);

            SendMessage(g_hEdit, WM_SETFONT, (WPARAM)g_hFontEdit, TRUE);
            ApplyDefaultEditCharacterFormat(g_hEdit);
            SendMessage(g_hSearch, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
            SendMessage(g_hTagFilter, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
            SendMessage(g_hTagEdit, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
            SendMessage(g_hList, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
            SendMessage(g_hStatusBar, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
            /* 状态栏高度由字体决定，可能大于 CreateWindow 时传入的 statusHeight；
               记录实际高度，供 WM_SIZE 与各面板底边对齐，避免左侧列表下框线压到状态栏上 */
            SendMessageW(g_hStatusBar, WM_SIZE, 0, 0);
            {
                RECT sbRc;
                GetWindowRect(g_hStatusBar, &sbRc);
                g_statusBarHeight = sbRc.bottom - sbRc.top;
                if (g_statusBarHeight <= 0) g_statusBarHeight = DPIS(22);
            }
            SendMessage(g_hSearchLabel, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
            SendMessage(g_hTagFilterLabel, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
            SendMessage(g_hTagEditLabel, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
            SendMessage(g_hSearchButton, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
            SendMessage(g_hCaseButton, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
            SendMessage(g_hDbSelectLabel, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);
            SendMessage(g_hDbSelect, WM_SETFONT, (WPARAM)g_hFontMain, TRUE);

            SetWindowSubclass(g_hEdit, EditSubclassProc, 0, 0);
            InstallFileDropTarget(g_hEdit);

            HMENU hMenu = CreateMenu();
            HMENU hFileMenu = CreatePopupMenu();
            AppendMenuW(hFileMenu, MF_STRING, ID_MENU_NEW, L"新建(&N)\tCtrl+N");
            AppendMenuW(hFileMenu, MF_STRING, ID_MENU_SAVE, L"保存(&S)\tCtrl+S");
            AppendMenuW(hFileMenu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(hFileMenu, MF_STRING, ID_MENU_INSERTFILE, L"插入文件(&F)...");
            AppendMenuW(hFileMenu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(hFileMenu, MF_STRING, ID_MENU_EXPORT_XML, L"导出 XML(&X)...");
            AppendMenuW(hFileMenu, MF_STRING, ID_MENU_IMPORT_XML, L"导入 XML(&M)...");
            AppendMenuW(hFileMenu, MF_STRING, ID_MENU_EXPORT_CSV, L"导出 CSV(&C)...");
            AppendMenuW(hFileMenu, MF_STRING, ID_MENU_IMPORT_CSV, L"导入 CSV(&V)...");
            AppendMenuW(hFileMenu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(hFileMenu, MF_STRING, ID_MENU_DELETE, L"删除(&R)\tCtrl+Del");
            AppendMenuW(hFileMenu, MF_STRING, ID_MENU_EXIT, L"退出(&Q)");
            AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hFileMenu, L"文件(&F)");

            HMENU hDatabaseMenu = CreatePopupMenu();
            AppendMenuW(hDatabaseMenu, MF_STRING, ID_DB_NEW, L"新建数据库(&N)...");
            AppendMenuW(hDatabaseMenu, MF_STRING, ID_DB_OPEN, L"打开数据库(&O)...");
            AppendMenuW(hDatabaseMenu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(hDatabaseMenu, MF_STRING, ID_DB_SHOWPATH, L"查看当前数据库路径");
            AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hDatabaseMenu, L"数据库(&D)");

            HMENU hSearchMenu = CreatePopupMenu();
            AppendMenuW(hSearchMenu, MF_STRING, ID_FIND_NEXT, L"向下查找(&8)\tCtrl+8");
            AppendMenuW(hSearchMenu, MF_STRING, ID_FIND_PREV, L"向上查找(&7)\tCtrl+7");
            AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hSearchMenu, L"搜索(&S)");

            HMENU hFormatMenu = CreatePopupMenu();
            AppendMenuW(hFormatMenu, MF_STRING, ID_FORMAT_FONT, L"字体...\tCtrl+Alt+F");
            AppendMenuW(hFormatMenu, MF_STRING, ID_FORMAT_COLOR, L"文字颜色...\tCtrl+Shift+C");
            AppendMenuW(hFormatMenu, MF_STRING, ID_FORMAT_HIGHLIGHT, L"高亮底色...\tCtrl+Shift+H");
            AppendMenuW(hFormatMenu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(hFormatMenu, MF_STRING, ID_FORMAT_SUPERSCRIPT, L"上标\tCtrl+Shift+P");
            AppendMenuW(hFormatMenu, MF_STRING, ID_FORMAT_SUBSCRIPT, L"下标\tCtrl+Shift+D");
            AppendMenuW(hFormatMenu, MF_STRING, ID_FORMAT_BULLET_LIST, L"项目符号\tCtrl+Shift+L");
            AppendMenuW(hFormatMenu, MF_STRING, ID_INSERT_TODO, L"待办事项");
            AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hFormatMenu, L"格式(&O)");

            HMENU hTableMenu = CreatePopupMenu();
            AppendMenuW(hTableMenu, MF_STRING, ID_TABLE_INSERT, L"⊞ 插入表格(&I)...");
            AppendMenuW(hTableMenu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(hTableMenu, MF_STRING, ID_TABLE_ADD_ROW, L"↧ 插入行(下方)(&R)");
            AppendMenuW(hTableMenu, MF_STRING, ID_TABLE_DEL_ROW, L"▤ 删除行(&W)");
            AppendMenuW(hTableMenu, MF_STRING, ID_TABLE_ADD_COL, L"↦ 插入列(右侧)(&C)");
            AppendMenuW(hTableMenu, MF_STRING, ID_TABLE_DEL_COL, L"▥ 删除列(&L)");
            AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hTableMenu, L"表格(&T)");

            HMENU hHelpMenu = CreatePopupMenu();
            AppendMenuW(hHelpMenu, MF_STRING, ID_MENU_HELP, L"指南(&H)\tF1");
            AppendMenuW(hHelpMenu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(hHelpMenu, MF_STRING, ID_MENU_ABOUT, L"关于(&A)");
            AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hHelpMenu, L"帮助(&H)");
            SetMenu(hwnd, hMenu);

            UpdateTagFilterCombo();
            SetTimer(hwnd, IDT_AUTOSAVE, AUTOSAVE_INTERVAL_MS, NULL);
            DragAcceptFiles(hwnd, TRUE);
            break;
        }        
        
        case WM_APP + 1: {
            CleanBlankNotes();
            EnsureAtLeastOneNote();
            RefreshNoteList(L"", L"所有笔记");
            
            int count = List_GetCount();
            if (count > 0) {
                List_SetSelected(0);
                int firstId = List_GetItemId(0);
                if (firstId != -1) {
                    LoadNoteContent(firstId);
                }
            }
            
            CancelSearchDebounceTimer();
            if (count == 1) {
                WCHAR displayText[512];
                if (List_GetItemText(0, displayText)) {
                    if (wcscmp(displayText, L"(无标题)") == 0) {
                        SetFocus(g_hEdit);
                        break;
                    }
                }
            }
            SetFocus(g_hSearch);
            break;
        }
        
        case WM_APP + 2:
            MarkCurrentNoteDirty();
            UpdateWordCount();
            break;        
        
        case WM_SIZE: {
            if (wParam == SIZE_MINIMIZED) break;

            int width = LOWORD(lParam);
            int height = HIWORD(lParam);
            int statusHeight = g_statusBarHeight > 0 ? g_statusBarHeight : DPIS(22);
            int listWidth = DPIS(240);
            int editLeft = listWidth + DPIS(20);
            int editWidth = width - editLeft - DPIS(10);
            if (editWidth < DPIS(50)) editWidth = DPIS(50);
            int availableHeight = height - statusHeight - DPIS(45);
            int editHeight = availableHeight - DPIS(35);
            if (editHeight < DPIS(100)) editHeight = DPIS(100);
            int listHeight = availableHeight;
            if (listHeight < DPIS(50)) listHeight = DPIS(50);
            
            int searchButtonX = (listWidth + DPIS(10)) - DPIS(40);
            int caseButtonX = editLeft;
            
            int searchWidth = searchButtonX - DPIS(55) - DPIS(5);
            if (searchWidth < DPIS(100)) searchWidth = DPIS(100);
            
            MoveWindow(g_hSearchLabel, DPIS(10), DPIS(12), DPIS(45), DPIS(20), TRUE);
            MoveWindow(g_hSearch, DPIS(55), DPIS(10), searchWidth, DPIS(24), TRUE);
            MoveWindow(g_hSearchButton, searchButtonX, DPIS(10), DPIS(40), DPIS(24), TRUE);
            MoveWindow(g_hCaseButton, caseButtonX, DPIS(10), DPIS(35), DPIS(24), TRUE);
            
            MoveWindow(g_hTagFilterLabel, caseButtonX + DPIS(35 + 10), DPIS(12), DPIS(75), DPIS(20), TRUE);
            MoveWindow(g_hTagFilter, caseButtonX + DPIS(35 + 10 + 75), DPIS(10), DPIS(150), DPIS(300), TRUE);
            
            MoveWindow(g_hDbSelectLabel, caseButtonX + DPIS(35 + 10 + 75 + 150 + 10), DPIS(12), DPIS(55), DPIS(20), TRUE);
            MoveWindow(g_hDbSelect, caseButtonX + DPIS(35 + 10 + 75 + 150 + 10 + 55), DPIS(10), DPIS(150), DPIS(300), TRUE);
            
            MoveWindow(g_hList, DPIS(10), DPIS(45), listWidth, listHeight, TRUE);
            ListView_SetColumnWidth(g_hList, 0, listWidth - GetSystemMetrics(SM_CXVSCROLL) - DPIS(4));
            MoveWindow(g_hEdit, editLeft, DPIS(45), editWidth, editHeight, TRUE);
            MoveWindow(g_hTagEditLabel, editLeft, editHeight + DPIS(50), DPIS(160), DPIS(20), TRUE);
            int tagEditWidth = editWidth - DPIS(175);
            if (tagEditWidth < DPIS(50)) tagEditWidth = DPIS(50);
            MoveWindow(g_hTagEdit, editLeft + DPIS(160), editHeight + DPIS(48), tagEditWidth, DPIS(24), TRUE);
            MoveWindow(g_hStatusBar, 0, height - statusHeight, width, statusHeight, TRUE);
            SendMessageW(g_hStatusBar, WM_SIZE, width, statusHeight);
            /* 窗口缩放后同步重算状态栏分区与文本裁剪，避免右侧信息被挤出 */
            {
                WCHAR curStatus[512] = {0};
                DWORD info = (DWORD)SendMessageW(g_hStatusBar, SB_GETTEXTLENGTHW, 2, 0);
                if (LOWORD(info) > 0 && LOWORD(info) < _countof(curStatus)) {
                    SendMessageW(g_hStatusBar, SB_GETTEXTW, 2, (LPARAM)curStatus);
                }
                SetStatusBarRightText(curStatus[0] ? curStatus : L"就绪");
            }
            break;
        }
        
        case WM_DROPFILES: {
            HDROP hDrop = (HDROP)wParam;
            UINT fileCount = DragQueryFileW(hDrop, 0xFFFFFFFF, NULL, 0);

            if (fileCount == 0) {
                DragFinish(hDrop);
                return 0;
            }

            if (g_hEdit && (GetWindowLongW(g_hEdit, GWL_STYLE) & ES_READONLY)) {
                DragFinish(hDrop);
                MessageBoxW(hwnd, L"当前笔记为只读，无法插入文件。",
                            L"提示", MB_ICONINFORMATION);
                return 0;
            }

            size_t fullPathsChars = 1;
            for (UINT i = 0; i < fileCount; i++) {
                UINT pathLen = DragQueryFileW(hDrop, i, NULL, 0);
                if (fullPathsChars > SIZE_MAX - (size_t)pathLen - 1) {
                    DragFinish(hDrop);
                    MessageBoxW(hwnd, L"拖放的文件路径总长度过大。",
                                L"错误", MB_ICONERROR);
                    return 0;
                }
                fullPathsChars += (size_t)pathLen + 1;
            }

            WCHAR *fileNames =
                (WCHAR*)calloc(fullPathsChars, sizeof(WCHAR));
            if (!fileNames) {
                DragFinish(hDrop);
                MessageBoxW(hwnd, L"内存不足", L"错误", MB_ICONERROR);
                return 0;
            }
            
            WCHAR *p = fileNames;
            for (UINT i = 0; i < fileCount; i++) {
                UINT pathLen = DragQueryFileW(hDrop, i, NULL, 0);
                if (pathLen > 0 &&
                    DragQueryFileW(hDrop, i, p, pathLen + 1) == pathLen) {
                    p += pathLen + 1;
                }
            }
            *p = 0;
            
            // 拖入文件：插入位置 = 松手点（释放点）。
            // 先把光标移到释放点，ProcessFileInsert 统一在“当前光标”处插入。
            // EM_CHARFROMPOS 返回 RichEdit 自己的字符索引（msftedit 下就是完整
            // 索引，不能取 LOWORD）；EM_EXSETSEL 对越界值自动钳制到文档范围，
            // 之后的位置全部由 RichEdit 自身状态（光标）决定，行为完全确定。
            POINT pt;
            if (DragQueryPoint(hDrop, &pt)) {
                MapWindowPoints(hwnd, g_hEdit, &pt, 1);
                RECT rcClient;
                GetClientRect(g_hEdit, &rcClient);

                const int PAD_X = 4;
                const int PAD_Y = 2;

                if (pt.x < PAD_X)  pt.x = PAD_X;
                if (pt.y < PAD_Y)  pt.y = PAD_Y;
                if (pt.x >= rcClient.right - PAD_X)   pt.x = rcClient.right - PAD_X - 1;
                if (pt.y >= rcClient.bottom - PAD_Y)  pt.y = rcClient.bottom - PAD_Y - 1;

                LRESULT charFromPosRes = SendMessage(g_hEdit, EM_CHARFROMPOS, 0, (LPARAM)&pt);
                int charPos = (int)charFromPosRes;
                if (charPos >= 0) {
                    CHARRANGE cr = {charPos, charPos};
                    SendMessage(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&cr);
                }
            }
            // 取不到释放点时不动光标：文件插入到现有光标位置

            WCHAR relDir[ATTACH_REL_MAX_CCH];
            if (!ChooseAttachmentDirModal(hwnd, relDir, _countof(relDir))) {
                free(fileNames);
                DragFinish(hDrop);
                return 0;
            }

            int successCount = ProcessFileInsert(fileNames, relDir);
            free(fileNames);
            DragFinish(hDrop);            

            if (successCount > 0) {
                WCHAR statusMsg[256];
                swprintf_s(statusMsg, _countof(statusMsg), L"拖放完成：成功复制 %d 个文件", successCount);
                UpdateStatusBar(statusMsg);
            } else if (fileCount > 0 && successCount == 0) {
                UpdateStatusBar(L"拖放失败：没有文件被成功复制");
            }
            
            return 0;
        }

        case WM_TIMER:
            if (g_searchDebounceTimerId != 0 &&
                wParam == g_searchDebounceTimerId) {
                KillTimer(hwnd, g_searchDebounceTimerId);
                g_searchDebounceTimerId = 0;
                TriggerSearchFromSearchBox(TRUE);
                return 0;
            }
            if (wParam == IDT_AUTOSAVE) {
                KillTimer(hwnd, IDT_AUTOSAVE);
                if (g_currentNoteId != -1) {
                    const char *checkSql = "SELECT read_only, encrypted FROM notes WHERE id = ?;";
                    sqlite3_stmt *checkStmt = NULL;
                    int isReadOnly = 0;
                    int isEncrypted = 0;
                    
                    if (sqlite3_prepare_v2(g_db, checkSql, -1, &checkStmt, NULL) == SQLITE_OK) {
                        sqlite3_bind_int(checkStmt, 1, g_currentNoteId);
                        if (sqlite3_step(checkStmt) == SQLITE_ROW) {
                            isReadOnly = sqlite3_column_int(checkStmt, 0);
                            isEncrypted = sqlite3_column_int(checkStmt, 1);
                        }
                        sqlite3_finalize(checkStmt);
                    }

                    /* 仅在当前笔记确有未保存改动时才自动保存：
                       否则每 180 秒全量 STREAMOUT + 写库 + 重建 FTS 索引，
                       还会无端刷新 modified 时间戳并闪"已自动保存"。 */
                    if (g_noteDirty && !isReadOnly && !isEncrypted) {
                        BOOL oldSilentMode = g_bSilentMode;
                        g_bSilentMode = TRUE;
                        BOOL saveOk = SaveCurrentNote();
                        g_bSilentMode = oldSilentMode;
                        if (saveOk) {
                            UpdateStatusBar(L"已自动保存");
                            SetTimer(hwnd, IDT_AUTOSAVE_RESET, AUTOSAVE_RESET_MS, NULL);
                        } else if (g_currentNoteId != -1 &&
                                   g_currentNoteId != g_editBoundNoteId) {
                            /* 串台拦截：保留 SaveCurrentNote 已写入状态栏的具体原因 */
                        } else {
                            UpdateStatusBar(L"自动保存失败！");
                        }
                    }
                }
                SetTimer(hwnd, IDT_AUTOSAVE, AUTOSAVE_INTERVAL_MS, NULL);
            } else if (wParam == IDT_AUTOSAVE_RESET) {
                KillTimer(hwnd, IDT_AUTOSAVE_RESET);
                if (g_hStatusBar) {
                    WCHAR currentMsg[512] = {0};
                    SendMessageW(g_hStatusBar, SB_GETTEXTW, 2, (LPARAM)currentMsg);
                    if (wcsstr(currentMsg, L"已自动保存") != NULL) {
                        UpdateStatusBar(L"就绪");
                    }
                }
            } else if (wParam == IDT_REFRESH_MARK) {
                KillTimer(hwnd, IDT_REFRESH_MARK);
                UpdateStatusBar(L"置顶已更新");
            } else if (wParam == IDT_DECRYPT_REHIGHLIGHT) {
                KillTimer(hwnd, IDT_DECRYPT_REHIGHLIGHT);
                HighlightSearchText();
            } else if (wParam == IDT_BRACKET_RECOLOR) {
                KillTimer(hwnd, IDT_BRACKET_RECOLOR);
                ApplyBracketLinkColors(g_hEdit);
            }
            break;

        case WM_APP + 100:
            HighlightSearchText();
            break;

        case WM_ATTACH_DROP_PICK: {
            AttachDropRequest *req = (AttachDropRequest*)lParam;
            WCHAR relDir[ATTACH_REL_MAX_CCH];

            if (!req) break;
            if (!g_hEdit) {
                free(req->files);
                free(req);
                return 0;
            }

            if (ChooseAttachmentDirModal(hwnd, relDir, _countof(relDir))) {
                int okCount;
                if (req->cp >= 0) {
                    CHARRANGE cr = {req->cp, req->cp};
                    SendMessage(g_hEdit, EM_EXSETSEL, 0, (LPARAM)&cr);
                }
                okCount = ProcessFileInsert(req->files, relDir);
                if (okCount > 0) {
                    WCHAR statusMsg[256];
                    _snwprintf_s(statusMsg, _countof(statusMsg), _TRUNCATE,
                                 L"拖放完成：成功复制 %d 个文件", okCount);
                    UpdateStatusBar(statusMsg);
                } else {
                    UpdateStatusBar(L"拖放失败：没有文件被成功复制");
                }
            }
            free(req->files);
            free(req);
            return 0;
        }

        case WM_OPEN_INTLINK: {
            // 内部链接导航（由 EN_LINK 投递，避免在控件通知回调内重载编辑器）
            /* 切库前已排队、但尚未处理的旧库跳转必须丢弃：
               否则会用旧库 noteId 加载新库同 ID 的另一篇笔记。 */
            if ((LONG)lParam != g_dbGeneration) break;
            int targetId = (int)wParam;
            int sourceId = g_currentNoteId;
            LoadNoteContent(targetId);
            if (g_currentNoteId == targetId) {
                // 记录后退历史：链接来源笔记入栈（供 Alt+← 返回）
                if (sourceId != -1 && sourceId != targetId) {
                    if (g_intLinkHistoryCount < INTLINK_HISTORY_MAX) {
                        g_intLinkHistory[g_intLinkHistoryCount++] = sourceId;
                    } else {
                        memmove(g_intLinkHistory, g_intLinkHistory + 1,
                                (INTLINK_HISTORY_MAX - 1) * sizeof(int));
                        g_intLinkHistory[INTLINK_HISTORY_MAX - 1] = sourceId;
                    }
                }
                SyncListToCurrentNote();
            }
            WCHAR statusMsg[512];
            swprintf_s(statusMsg, _countof(statusMsg), L"已打开链接笔记：%s", g_intLinkOpenTitle);
            UpdateStatusBar(statusMsg);
            break;
        }

        case WM_INTLINK_BACK: {
            // Alt+← 后退：回到最近一次点击内部链接时所在的笔记
            if (g_intLinkHistoryCount <= 0) {
                UpdateStatusBar(L"没有可返回的笔记");
                break;
            }
            int backId = g_intLinkHistory[--g_intLinkHistoryCount];
            LoadNoteContent(backId);
            if (g_currentNoteId == backId) {
                SyncListToCurrentNote();
                WCHAR statusMsg[512];
                swprintf_s(statusMsg, _countof(statusMsg), L"已返回上一笔记：%s（Alt+← 继续后退）",
                           g_currentNoteTitle);
                UpdateStatusBar(statusMsg);
            }
            break;
        }

        case WM_NOTIFY: {
            LPNMHDR pnmh = (LPNMHDR)lParam;
            if (pnmh && pnmh->idFrom == ID_LIST) {
                if (pnmh->code == LVN_GETDISPINFOW) {
                    NMLVDISPINFOW *di = (NMLVDISPINFOW *)lParam;
                    int i = di->item.iItem;
                    if (i >= 0 && i < g_noteItemCount) {
                        if (di->item.mask & LVIF_TEXT && di->item.cchTextMax > 0) {
                            wcsncpy(di->item.pszText, g_noteItems[i].display, di->item.cchTextMax - 1);
                            di->item.pszText[di->item.cchTextMax - 1] = 0;
                        }
                    }
                } else if (pnmh->code == LVN_ITEMCHANGED) {
                    LPNMLISTVIEW pnmv = (LPNMLISTVIEW)lParam;
                    if (!g_suppressListNotify &&
                        (pnmv->uOldState & LVIS_SELECTED) != (pnmv->uNewState & LVIS_SELECTED) &&
                        (pnmv->uNewState & LVIS_SELECTED)) {
                        /* 多选开启后，Shift 一次会选中一整段；只让"带焦点的那一项"
                           （即用户实际点中的那条）触发载入，避免连开多篇笔记。 */
                        BOOL isFocus = (pnmv->uNewState & LVIS_FOCUSED) != 0;
                        if (!isFocus) {
                            int focused = ListView_GetNextItem(g_hList, -1, LVNI_FOCUSED);
                            isFocus = (focused == pnmv->iItem);
                        }
                        if (isFocus) {
                            int noteId = List_GetItemId(pnmv->iItem);
                            if (noteId != -1) LoadNoteContent(noteId);
                        }
                    }
                }
            } else if (pnmh->idFrom == ID_EDIT && pnmh->code == EN_LINK) {
                // 内部链接：单击导航，Ctrl+单击放光标不导航
                ENLINK *el = (ENLINK*)lParam;
                if (el->msg == WM_LBUTTONUP &&
                    !(GetKeyState(VK_CONTROL) & 0x8000)) {
                    if (OpenInternalLinkFromEnlink(el)) return TRUE;
                }
            }
            break;
        }

        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            
            if (id == ID_EDIT && code == EN_CHANGE) {
                /* 方括号链接着色自身触发的变更：不算用户修改，也不重排着色 */
                if (g_applyingBracketLinkColor) break;
                if (!g_loadingNote && g_currentNoteId != -1) {
                    int isReadOnly = (GetWindowLongW(g_hEdit, GWL_STYLE) & ES_READONLY) ? 1 : 0;
                    if (isReadOnly) {
                         break;
                    }
                    MarkCurrentNoteDirty();
                    UpdateWordCount();
                    ScheduleBracketRecolor();
                }
                break;
            }
            if (id == ID_TAG_EDIT && code == EN_CHANGE) {
                if (!g_loadingNote && g_currentNoteId != -1 &&
                    IsWindowEnabled(g_hTagEdit) &&
                    !(GetWindowLongW(g_hTagEdit, GWL_STYLE) & ES_READONLY)) {
                    MarkCurrentNoteDirty();
                }
                break;
            }

            int isReadOnlyNow = (g_hEdit && (GetWindowLongW(g_hEdit, GWL_STYLE) & ES_READONLY)) ? 1 : 0;
            if (isReadOnlyNow) {
                if (id == ID_FORMAT_BOLD || id == ID_FORMAT_FONT ||
                    id == ID_FORMAT_COLOR || id == ID_FORMAT_HIGHLIGHT ||
                    id == ID_FORMAT_SUPERSCRIPT || id == ID_FORMAT_SUBSCRIPT || id == ID_FORMAT_BULLET_LIST ||
                    id == ID_INSERT_TODO ||
                    id == ID_TABLE_INSERT || id == ID_TABLE_ADD_ROW || id == ID_TABLE_DEL_ROW ||
                    id == ID_TABLE_ADD_COL || id == ID_TABLE_DEL_COL ||
                    id == ID_EDIT_PASTE_PLAIN || id == ID_MENU_INSERTFILE || id == ID_INSERT_DATE) {
                    UpdateStatusBar(L"当前笔记为只读模式，无法修改格式");
                    break;
                }
            }

            if (id == ID_FORMAT_BOLD) {
                if (GetFocus() == g_hEdit) {
                    ToggleBold(g_hEdit);
                    MarkCurrentNoteDirty();
                }
                break;
            }
            if (id == ID_FORMAT_FONT) {
                if (ShowFontDialog(g_hEdit, g_hMainWnd)) {
                    MarkCurrentNoteDirty();
                }
                break;
            }
            if (id == ID_FORMAT_COLOR) {
                if (ShowColorDialog(g_hEdit, g_hMainWnd)) {
                    MarkCurrentNoteDirty();
                }
                break;
            }
            if (id == ID_FORMAT_HIGHLIGHT) {
                if (ShowHighlightDialog(g_hEdit, g_hMainWnd)) {
                    MarkCurrentNoteDirty();
                }
                break;
            }
            if (id == ID_FORMAT_SUPERSCRIPT) {
                ToggleSuperScript(g_hEdit);
                MarkCurrentNoteDirty();
                break;
            }
            if (id == ID_FORMAT_SUBSCRIPT) {
                ToggleSubScript(g_hEdit);
                MarkCurrentNoteDirty();
                break;
            }
            if (id == ID_FORMAT_BULLET_LIST) {
                ApplyBulletList(g_hEdit);
                break;
            }
            if (id == ID_INSERT_TODO) {
                InsertTodoItem(g_hEdit);
                break;
            }
            if (id == ID_INSERT_DATE) {
                SYSTEMTIME st;
                GetLocalTime(&st);
                WCHAR dateStr[32];
                wsprintfW(dateStr, L"%04d-%02d-%02d", st.wYear, st.wMonth, st.wDay);
                SendMessageW(g_hEdit, EM_REPLACESEL, TRUE, (LPARAM)dateStr);
                MarkCurrentNoteDirty();
                SetFocus(g_hEdit);
                break;
            }
            if (id == ID_EDIT_PASTE_PLAIN) {
                SendMessage(g_hEdit, EM_PASTESPECIAL, CF_UNICODETEXT, 0);
                break;
            }
            if (id == ID_EDIT_SELECT_ALL) {
                SelectAllRich(g_hEdit);
                break;
            }
            if (id == ID_FIND_NEXT) {
                FindNextMatch();
                break;
            }
            if (id == ID_FIND_PREV) {
                FindPrevMatch();
                break;
            }
            
            if (id == ID_SEARCH_BUTTON) {
                CancelSearchDebounceTimer();
                TriggerSearchFromSearchBox(TRUE);
                break;
            }

            if (id == ID_CASE_BUTTON) {
                g_searchMode = (g_searchMode + 1) % 3;
                
                const WCHAR *modeMsg = NULL;
                if (g_searchMode == 0) {
                    SetWindowTextW(g_hCaseButton, L"Aa");
                    modeMsg = L"搜索模式：不区分大小写";
                } else if (g_searchMode == 1) {
                    SetWindowTextW(g_hCaseButton, L"A/a");
                    modeMsg = L"搜索模式：区分大小写";
                } else {
                    SetWindowTextW(g_hCaseButton, L"T");
                    modeMsg = L"搜索模式：仅标题";
                }

                WCHAR keyword[SEARCH_KEYWORD_MAX], tagFilter[128];
                GetWindowTextW(g_hSearch, keyword, SEARCH_KEYWORD_MAX);
                if (GetWindowTextLengthW(g_hTagFilter) > 0) {
                    GetWindowTextW(g_hTagFilter, tagFilter, 128);
                } else {
                    wcscpy(tagFilter, L"所有笔记");
                }
                
                RefreshNoteList(keyword, tagFilter);
                wcscpy_s(g_lastSearchKeyword, _countof(g_lastSearchKeyword), keyword);
                
                if (g_currentNoteId != -1 && wcslen(keyword) > 0) {
                    HighlightSearchText();
                } else if (wcslen(keyword) == 0) {
                    int len = GetWindowTextLengthW(g_hEdit);
                    SetSelectionRich(g_hEdit, len, len);
                    UpdateStatusBar(L"就绪");
                }
                
                UpdateStatusBar(modeMsg);
                break;
            }

            if (id == ID_DB_NEW) {
                SwitchDatabaseDialog(hwnd, TRUE);
                break;
            }
            if (id == ID_DB_OPEN) {
                SwitchDatabaseDialog(hwnd, FALSE);
                break;
            }
            if (id == ID_DB_SHOWPATH) {
                MessageBoxW(hwnd, g_currentDbPath, L"当前数据库路径", MB_OK | MB_ICONINFORMATION);
                break;
            }
            
            if (id == ID_DB_SELECT && code == CBN_SELCHANGE) {
                int sel = SendMessage(g_hDbSelect, CB_GETCURSEL, 0, 0);
                if (sel != CB_ERR) {
                    LRESULT itemData =
                        SendMessage(g_hDbSelect, CB_GETITEMDATA, sel, 0);
                    if (itemData != CB_ERR && itemData != 0) {
                        WCHAR *filename = (WCHAR*)itemData;
                        WCHAR fullPath[MAX_PATH * 2];
                        if (wcschr(filename, L'\\')) {
                            // 外部数据库条目：itemdata 存的是完整路径
                            wcsncpy_s(fullPath, _countof(fullPath), filename, _TRUNCATE);
                        } else {
                            _snwprintf_s(fullPath, _countof(fullPath), _TRUNCATE, L"%s\\%s", g_databasesDir, filename);
                        }
                        if (GetFileAttributesW(fullPath) != INVALID_FILE_ATTRIBUTES) {
                            if (!OpenOrCreateDatabase(fullPath)) {
                                UpdateDbSelectCombo();
                            }
                        } else {
                            MessageBoxW(hwnd,
                                        L"所选数据库文件不存在或无法访问。",
                                        L"切换失败", MB_ICONWARNING);
                            UpdateDbSelectCombo();
                        }
                    } else {
                        UpdateDbSelectCombo();
                    }
                }
                break;
            }

            if (id == ID_SEARCH && code == EN_CHANGE) {
                ScheduleSearchDebounceTimer();
                break;
            }

            if (id == ID_TAG_FILTER && code == CBN_SELCHANGE) {
                WCHAR keyword[SEARCH_KEYWORD_MAX], tagFilter[128];
                GetWindowTextW(g_hSearch, keyword, SEARCH_KEYWORD_MAX);
                if (GetWindowTextLengthW(g_hTagFilter) > 0) {
                    GetWindowTextW(g_hTagFilter, tagFilter, 128);
                } else {
                    wcscpy(tagFilter, L"所有笔记");
                }
                RefreshNoteList(keyword, tagFilter);
                break;
            }

            if (id >= ID_TABLE_INSERT && id <= ID_TABLE_DEL_COL) {
                DoTableCommand(hwnd, id);
                break;
            }
            
            if (id == ID_MENU_NEW) {
                NewNote();
            } else if (id == ID_MENU_SAVE) {
                SaveCurrentNote();
            } else if (id == ID_MENU_DELETE) {
                if (g_currentNoteId != -1) {
                    if (MessageBoxW(hwnd, L"确定要删除当前笔记吗？", L"确认", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                        DeleteNote();
                    }
                }
            } else if (id == ID_MENU_INSERTFILE) {   
                InsertFile();                        
            } else if (id == ID_MENU_EXPORT_XML) {
                ExportToXML(hwnd);
            } else if (id == ID_MENU_IMPORT_XML) {
                ImportFromXML(hwnd);
            } else if (id == ID_MENU_EXPORT_CSV) {
                ExportToCSV(hwnd);
            } else if (id == ID_MENU_IMPORT_CSV) {
                ImportFromCSV(hwnd);
            } else if (id == ID_MENU_HELP) {
                ShowHelpTips(hwnd);
            } else if (id == ID_MENU_ABOUT) {
                ShowAboutDialog(hwnd);
            } else if (id == ID_MENU_EXIT) {
                SendMessage(hwnd, WM_CLOSE, 0, 0);
            }
            break;
        }
        
        case WM_CONTEXTMENU: {
            g_lastCtxMenuTick = GetTickCount();   // 防补发菜单与原生菜单重复
            HWND hCtrl = (HWND)wParam;
            
            if (hCtrl == g_hEdit) {
                POINT pt;
                GetCursorPos(&pt);
                
                POINT clientPt = pt;
                ScreenToClient(g_hEdit, &clientPt);
                LRESULT charFromPosRes3 = SendMessage(g_hEdit, EM_CHARFROMPOS, 0, (LPARAM)&clientPt);
                int charPos = (int)charFromPosRes3;
                if (charPos >= 0) {
                    WCHAR line[2048];
                    int lineStart = -1;
                    if (ExtractRealTextLineAtClickEx(g_hEdit, charPos, line,
                                                     _countof(line), &lineStart) &&
                        (wcsstr(line, L"snowlite://file/") != NULL ||
                         FindAttachMarkInLine(line, NULL) != NULL)) {
                        /* 触发条件放宽为"行内有附件域 或 行首有 » / >>"：
                           Win7 的文本流里 » 后可能没有空格，按前缀判定会漏掉。 */
                        WCHAR rightClickedLine[2048] = {0};
                        wcscpy_s(rightClickedLine, _countof(rightClickedLine), line);
                        g_ctxClickPos = charPos;
                        g_ctxLineStart = lineStart;
                        HMENU hFileMenu = CreatePopupMenu();
                        AppendMenuW(hFileMenu, MF_STRING, 2004, L"打开文件");
                        AppendMenuW(hFileMenu, MF_STRING, ID_MENU_SAVE_FILE_AS, L"另存文件到...");
                        AppendMenuW(hFileMenu, MF_STRING, 2005, L"打开文件所在文件夹");
                        int fcmd = TrackPopupMenu(hFileMenu, TPM_RETURNCMD | TPM_NONOTIFY,
                                                  pt.x, pt.y, 0, hwnd, NULL);
                        /* 点击位置必须等命令执行完再清：ResolveAttachmentNamesFromMenu
                           靠 g_ctxClickPos/g_ctxLineStart 在同行多个附件里选"被点的那个"。
                           之前先清再分发，cpInLine 恒为 -1 → 总是取第一个域，
                           同行多附件时右键会打开/定位错文件。 */
                        if (fcmd == 2004) OpenAttachmentLineFromMenu(rightClickedLine);
                        else if (fcmd == ID_MENU_SAVE_FILE_AS) SaveFileAsFromLine(rightClickedLine);
                        else if (fcmd == 2005) RevealAttachmentLineFromMenu(rightClickedLine);
                        g_ctxClickPos = -1;
                        g_ctxLineStart = -1;
                        DestroyMenu(hFileMenu);
                        break;
                    }
                }
                
                CHARRANGE cr = {0, 0};
                SendMessage(g_hEdit, EM_EXGETSEL, 0, (LPARAM)&cr);
                BOOL hasSelection = (cr.cpMax - cr.cpMin > 0);
                int isReadOnlyCtx = (GetWindowLongW(g_hEdit, GWL_STYLE) & ES_READONLY) ? 1 : 0;
                
                HMENU hPopupMenu = CreatePopupMenu();
                
                AppendMenuW(hPopupMenu, MF_STRING, 2001, L"剪切(&T)\tCtrl+X");
                if (hasSelection && !isReadOnlyCtx) {
                    EnableMenuItem(hPopupMenu, 2001, MF_ENABLED);
                } else {
                    EnableMenuItem(hPopupMenu, 2001, MF_GRAYED);
                }
                
                AppendMenuW(hPopupMenu, MF_STRING, 2002, L"复制(&C)\tCtrl+C");
                if (hasSelection) {
                    EnableMenuItem(hPopupMenu, 2002, MF_ENABLED);
                } else {
                    EnableMenuItem(hPopupMenu, 2002, MF_GRAYED);
                }
                
                AppendMenuW(hPopupMenu, MF_STRING, 2003, L"带格式粘贴(&P)\tCtrl+V");
                if (!isReadOnlyCtx) {
                    EnableMenuItem(hPopupMenu, 2003, MF_ENABLED);
                } else {
                    EnableMenuItem(hPopupMenu, 2003, MF_GRAYED);
                }
                AppendMenuW(hPopupMenu, MF_STRING, ID_EDIT_PASTE_PLAIN, L"纯文本粘贴(&U)");
                if (!isReadOnlyCtx) {
                    EnableMenuItem(hPopupMenu, ID_EDIT_PASTE_PLAIN, MF_ENABLED);
                } else {
                    EnableMenuItem(hPopupMenu, ID_EDIT_PASTE_PLAIN, MF_GRAYED);
                }
                
                AppendMenuW(hPopupMenu, MF_SEPARATOR, 0, NULL);
                AppendMenuW(hPopupMenu, MF_STRING, ID_EDIT_SELECT_ALL, L"全选(&A)\tCtrl+A");
                AppendMenuW(hPopupMenu, MF_SEPARATOR, 0, NULL);
                AppendMenuW(hPopupMenu, MF_STRING, ID_FORMAT_FONT, L"字体...\tCtrl+Alt+F");
                AppendMenuW(hPopupMenu, MF_STRING, ID_FORMAT_COLOR, L"文字颜色...\tCtrl+Shift+C");
                AppendMenuW(hPopupMenu, MF_STRING, ID_FORMAT_HIGHLIGHT, L"高亮底色...\tCtrl+Shift+H");
                AppendMenuW(hPopupMenu, MF_STRING, ID_FORMAT_SUPERSCRIPT, L"上标\tCtrl+Shift+P");
                AppendMenuW(hPopupMenu, MF_STRING, ID_FORMAT_SUBSCRIPT, L"下标\tCtrl+Shift+D");
                AppendMenuW(hPopupMenu, MF_STRING, ID_FORMAT_BULLET_LIST, L"项目符号\tCtrl+Shift+L");
                AppendMenuW(hPopupMenu, MF_SEPARATOR, 0, NULL);
                AppendMenuW(hPopupMenu, MF_STRING, ID_INSERT_TODO, L"待办事项");
                AppendMenuW(hPopupMenu, MF_STRING, ID_MENU_INSERTFILE, L"插入文件(&F)...");
                AppendMenuW(hPopupMenu, MF_STRING, ID_MENU_ADD_INTLINK, L"建立内部链接(&L)...");
                if (hasSelection && !isReadOnlyCtx) {
                    EnableMenuItem(hPopupMenu, ID_MENU_ADD_INTLINK, MF_ENABLED);
                } else {
                    EnableMenuItem(hPopupMenu, ID_MENU_ADD_INTLINK, MF_GRAYED);
                }
                AppendMenuW(hPopupMenu, MF_SEPARATOR, 0, NULL);
                AppendMenuW(hPopupMenu, MF_STRING, ID_TABLE_INSERT, L"⊞ 插入表格...");
                AppendMenuW(hPopupMenu, MF_STRING, ID_TABLE_ADD_ROW, L"↧ 插入行(下方)");
                AppendMenuW(hPopupMenu, MF_STRING, ID_TABLE_DEL_ROW, L"▤ 删除行");
                AppendMenuW(hPopupMenu, MF_STRING, ID_TABLE_ADD_COL, L"↦ 插入列(右侧)");
                AppendMenuW(hPopupMenu, MF_STRING, ID_TABLE_DEL_COL, L"▥ 删除列");

                if (isReadOnlyCtx) {
                    EnableMenuItem(hPopupMenu, ID_FORMAT_FONT, MF_GRAYED);
                    EnableMenuItem(hPopupMenu, ID_FORMAT_COLOR, MF_GRAYED);
                    EnableMenuItem(hPopupMenu, ID_FORMAT_HIGHLIGHT, MF_GRAYED);
                    EnableMenuItem(hPopupMenu, ID_FORMAT_SUPERSCRIPT, MF_GRAYED);
                    EnableMenuItem(hPopupMenu, ID_FORMAT_SUBSCRIPT, MF_GRAYED);
                    EnableMenuItem(hPopupMenu, ID_FORMAT_BULLET_LIST, MF_GRAYED);
                    EnableMenuItem(hPopupMenu, ID_INSERT_TODO, MF_GRAYED);
                    EnableMenuItem(hPopupMenu, ID_MENU_INSERTFILE, MF_GRAYED);
                    EnableMenuItem(hPopupMenu, ID_TABLE_INSERT, MF_GRAYED);
                    EnableMenuItem(hPopupMenu, ID_TABLE_ADD_ROW, MF_GRAYED);
                    EnableMenuItem(hPopupMenu, ID_TABLE_DEL_ROW, MF_GRAYED);
                    EnableMenuItem(hPopupMenu, ID_TABLE_ADD_COL, MF_GRAYED);
                    EnableMenuItem(hPopupMenu, ID_TABLE_DEL_COL, MF_GRAYED);
                }
                
                int cmd = TrackPopupMenu(hPopupMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, NULL);
                
                if (cmd >= ID_TABLE_INSERT && cmd <= ID_TABLE_DEL_COL) {
                    if (!isReadOnlyCtx) DoTableCommand(hwnd, cmd);
                    else UpdateStatusBar(L"当前笔记为只读模式，无法修改");
                } else if (cmd == 2001) {
                    if (!isReadOnlyCtx) SendMessage(g_hEdit, WM_CUT, 0, 0);
                    else UpdateStatusBar(L"当前笔记为只读模式，无法剪切");
                } else if (cmd == 2002) {
                    SendMessage(g_hEdit, WM_COPY, 0, 0);
                } else if (cmd == 2003) {
                    if (!isReadOnlyCtx) SendMessage(g_hEdit, WM_PASTE, 0, 0);
                    else UpdateStatusBar(L"当前笔记为只读模式，无法粘贴");
                } else if (cmd == ID_EDIT_PASTE_PLAIN) {
                    if (!isReadOnlyCtx) SendMessage(g_hEdit, EM_PASTESPECIAL, CF_UNICODETEXT, 0);
                    else UpdateStatusBar(L"当前笔记为只读模式，无法粘贴");
                } else if (cmd == ID_EDIT_SELECT_ALL) {
                    SelectAllRich(g_hEdit);
                } else if (cmd == ID_FORMAT_FONT) {
                    if (!isReadOnlyCtx) {
                        if (ShowFontDialog(g_hEdit, g_hMainWnd)) MarkCurrentNoteDirty();
                    } else {
                        UpdateStatusBar(L"当前笔记为只读模式，无法修改格式");
                    }
                } else if (cmd == ID_FORMAT_COLOR) {
                    if (!isReadOnlyCtx) {
                        if (ShowColorDialog(g_hEdit, g_hMainWnd)) MarkCurrentNoteDirty();
                    } else {
                        UpdateStatusBar(L"当前笔记为只读模式，无法修改格式");
                    }
                } else if (cmd == ID_FORMAT_HIGHLIGHT) {
                    if (!isReadOnlyCtx) {
                        if (ShowHighlightDialog(g_hEdit, g_hMainWnd)) MarkCurrentNoteDirty();
                    } else {
                        UpdateStatusBar(L"当前笔记为只读模式，无法修改格式");
                    }
                } else if (cmd == ID_FORMAT_SUPERSCRIPT) {
                    if (!isReadOnlyCtx) { ToggleSuperScript(g_hEdit); MarkCurrentNoteDirty(); }
                    else UpdateStatusBar(L"当前笔记为只读模式，无法修改格式");
                } else if (cmd == ID_FORMAT_SUBSCRIPT) {
                    if (!isReadOnlyCtx) { ToggleSubScript(g_hEdit); MarkCurrentNoteDirty(); }
                    else UpdateStatusBar(L"当前笔记为只读模式，无法修改格式");
                } else if (cmd == ID_FORMAT_BULLET_LIST) {
                    if (!isReadOnlyCtx) { ApplyBulletList(g_hEdit); }
                    else UpdateStatusBar(L"当前笔记为只读模式，无法修改格式");
                } else if (cmd == ID_INSERT_TODO) {
                    if (!isReadOnlyCtx) { InsertTodoItem(g_hEdit); }
                    else UpdateStatusBar(L"当前笔记为只读模式，无法修改格式");
                } else if (cmd == ID_MENU_INSERTFILE) {
                    if (!isReadOnlyCtx) InsertFile();
                    else UpdateStatusBar(L"当前笔记为只读模式，无法插入文件");
                } else if (cmd == ID_MENU_ADD_INTLINK) {
                    if (!isReadOnlyCtx) CreateInternalLinkFromSelection(hwnd);
                    else UpdateStatusBar(L"当前笔记为只读模式，无法建立链接");
                }

                DestroyMenu(hPopupMenu);
                break;
            }
            if (hCtrl == g_hList) {
                POINT pt;
                int sel = -1;
                if (lParam == (LPARAM)-1) {
                    sel = List_GetSelectedIndex();
                    if (sel >= 0) {
                        RECT itemRect;
                        if (ListView_GetItemRect(g_hList, sel, &itemRect, LVIR_BOUNDS)) {
                            pt.x = itemRect.left + 8;
                            pt.y = itemRect.bottom;
                            ClientToScreen(g_hList, &pt);
                        } else {
                            GetCursorPos(&pt);
                        }
                    }
                } else {
                    pt.x = GET_X_LPARAM(lParam);
                    pt.y = GET_Y_LPARAM(lParam);
                    POINT clientPt = pt;
                    ScreenToClient(g_hList, &clientPt);
                    LVHITTESTINFO ht = {0};
                    ht.pt = clientPt;
                    int hit = ListView_HitTest(g_hList, &ht);
                    if (hit >= 0) {
                        sel = hit;
                    }
                }
                if (sel != LB_ERR && sel >= 0) {
                    int noteId = List_GetItemId(sel);
                    int selIds[BATCH_READONLY_MAX_IDS];
                    int selCount = 0;
                    int totalSelected = 1;   /* 真实选中条数（可能大于 selCount） */
                    BOOL hitSelected =
                        (ListView_GetItemState(g_hList, sel, LVIS_SELECTED) & LVIS_SELECTED) != 0;

                    if (!hitSelected) {
                        /* 右键点在未选中的项上：按常规收成单选并载入该笔记 */
                        List_SetSelected(sel);
                        selIds[0] = noteId;
                        selCount = 1;
                        totalSelected = 1;
                        LoadNoteContent(noteId);
                        if (g_currentNoteId != noteId) {
                            break;
                        }
                    } else {
                        /* 右键点在已选中的项上：保留多选，只把焦点移到该项 */
                        selCount = List_GetSelectedIds(selIds, _countof(selIds));
                        if (selCount <= 0) {
                            selIds[0] = noteId;
                            selCount = 1;
                        }
                        /* 选中条数超过数组容量时，selCount 只到上限；真实条数要单独数，
                           否则超出部分会被静默丢弃，用户还以为全部生效了 */
                        totalSelected = List_GetSelectedCount();
                        if (totalSelected < selCount) totalSelected = selCount;
                        g_suppressListNotify = TRUE;
                        ListView_SetItemState(g_hList, sel, LVIS_FOCUSED, LVIS_FOCUSED);
                        g_suppressListNotify = FALSE;
                        if (noteId != g_currentNoteId) {
                            LoadNoteContent(noteId);
                            if (g_currentNoteId != noteId) {
                                break;
                            }
                        }
                    }

                    /* 按选中项当前只读状态统计可执行条数，只启用真正有效的菜单项：
                       取消只读时跳过已加密笔记（须先解密），与 SetReadOnlyForNotes 规则一致。 */
                    int settableCount = 0;
                    int clearableCount = 0;
                    sqlite3_stmt *roStmt = NULL;
                    if (sqlite3_prepare_v2(g_db, "SELECT read_only, encrypted FROM notes WHERE id = ?;",
                                           -1, &roStmt, NULL) == SQLITE_OK) {
                        for (int i = 0; i < selCount; i++) {
                            sqlite3_reset(roStmt);
                            sqlite3_bind_int(roStmt, 1, selIds[i]);
                            if (sqlite3_step(roStmt) != SQLITE_ROW) continue;
                            int ro = sqlite3_column_int(roStmt, 0);
                            int enc = sqlite3_column_int(roStmt, 1);
                            if (ro) {
                                if (!enc) clearableCount++;
                            } else {
                                settableCount++;
                            }
                        }
                        sqlite3_finalize(roStmt);
                    }

                    HMENU hPopupMenu = CreatePopupMenu();
                    WCHAR roLabel[128];
                    AppendMenuW(hPopupMenu, MF_STRING, ID_MENU_COPY_TITLE, L"复制标题");
                    AppendMenuW(hPopupMenu, MF_SEPARATOR, 0, NULL);
                    AppendMenuW(hPopupMenu, MF_STRING, ID_MENU_MARK, L"置顶/取消置顶");
                    AppendMenuW(hPopupMenu, MF_STRING, ID_MENU_ENCRYPT, L"笔记加密/解密");
                    /* 选中条数超出单次处理上限时，菜单上就要写明本次处理多少、共选多少，
                       不能让用户点下去才发现少改了一大批 */
                    BOOL truncated = (totalSelected > selCount);
                    if (selCount > 1 || truncated) {
                        if (truncated) {
                            _snwprintf_s(roLabel, _countof(roLabel), _TRUNCATE,
                                         L"设为只读（本次 %d 条 / 共选 %d 条）",
                                         settableCount, totalSelected);
                        } else {
                            _snwprintf_s(roLabel, _countof(roLabel), _TRUNCATE,
                                         L"设为只读（%d 条）", settableCount);
                        }
                        AppendMenuW(hPopupMenu,
                                    settableCount > 0 ? MF_STRING : (MF_STRING | MF_GRAYED),
                                    ID_LIST_SET_READONLY, roLabel);
                        if (truncated) {
                            _snwprintf_s(roLabel, _countof(roLabel), _TRUNCATE,
                                         L"取消只读（本次 %d 条 / 共选 %d 条）",
                                         clearableCount, totalSelected);
                        } else {
                            _snwprintf_s(roLabel, _countof(roLabel), _TRUNCATE,
                                         L"取消只读（%d 条）", clearableCount);
                        }
                        AppendMenuW(hPopupMenu,
                                    clearableCount > 0 ? MF_STRING : (MF_STRING | MF_GRAYED),
                                    ID_LIST_CLEAR_READONLY, roLabel);
                    } else if (settableCount == 0 && clearableCount > 0) {
                        AppendMenuW(hPopupMenu, MF_STRING, ID_LIST_CLEAR_READONLY, L"取消只读");
                    } else {
                        AppendMenuW(hPopupMenu,
                                    settableCount > 0 ? MF_STRING : (MF_STRING | MF_GRAYED),
                                    ID_LIST_SET_READONLY, L"设为只读");
                    }
                    AppendMenuW(hPopupMenu, MF_SEPARATOR, 0, NULL);
                    AppendMenuW(hPopupMenu, MF_STRING, ID_MENU_DELETE_NOTE, L"删除笔记");
                    
                    int cmd = TrackPopupMenu(hPopupMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, NULL);
                    
                    if (cmd == ID_MENU_COPY_TITLE) {
                        const char *titleSql = "SELECT title FROM notes WHERE id = ?;";
                        sqlite3_stmt *titleStmt = NULL;
                        if (sqlite3_prepare_v2(g_db, titleSql, -1, &titleStmt, NULL) == SQLITE_OK) {
                            sqlite3_bind_int(titleStmt, 1, noteId);
                            if (sqlite3_step(titleStmt) == SQLITE_ROW) {
                                const char *title = (const char*)sqlite3_column_text(titleStmt, 0);
                                WCHAR wtitle[512];
                                if (title && title[0]) {
                                    UTF8ToWide(title, wtitle, 512);
                                } else {
                                    wcscpy(wtitle, L"(无标题)");
                                }
                                
                                if (OpenClipboard(hwnd)) {
                                    EmptyClipboard();
                                    int len = (wcslen(wtitle) + 1) * sizeof(WCHAR);
                                    HGLOBAL hGlobal = GlobalAlloc(GMEM_MOVEABLE, len);
                                    if (hGlobal) {
                                        void *pBuf = GlobalLock(hGlobal);
                                        if (pBuf) {
                                            memcpy(pBuf, wtitle, len);
                                            GlobalUnlock(hGlobal);
                                            
                                            if (SetClipboardData(CF_UNICODETEXT, hGlobal) != NULL) {
                                                UpdateStatusBar(L"标题已复制到剪贴板");
                                            } else {
                                                GlobalFree(hGlobal);
                                                UpdateStatusBar(L"复制失败：剪贴板被占用");
                                            }
                                        } else {
                                            GlobalFree(hGlobal);
                                            UpdateStatusBar(L"复制失败：内存锁定错误");
                                        }
                                    } else {
                                        UpdateStatusBar(L"复制失败：内存不足");
                                    }
                                    CloseClipboard();
                                } else {
                                    UpdateStatusBar(L"复制失败：无法打开剪贴板");
                                }
                            }
                            sqlite3_finalize(titleStmt);
                        }
                    } else if (cmd == ID_MENU_MARK) {
                        MarkNote(noteId);
                    } else if (cmd == ID_MENU_ENCRYPT) {
                        EncryptNote(noteId);
                    } else if (cmd == ID_LIST_SET_READONLY) {
                        SetReadOnlyForNotes(selIds, selCount, TRUE, totalSelected);
                    } else if (cmd == ID_LIST_CLEAR_READONLY) {
                        SetReadOnlyForNotes(selIds, selCount, FALSE, totalSelected);
                    } else if (cmd == ID_MENU_DELETE_NOTE) {
                        DeleteNoteById(noteId);
                    }
                    DestroyMenu(hPopupMenu);
                }
                break;
            }
            break;
        }            

        case WM_QUERYENDSESSION:
            if (g_currentNoteId != -1 && g_noteDirty && !IsNoteReadOnly(g_currentNoteId)) {
                BOOL oldSilentMode = g_bSilentMode;
                g_bSilentMode = TRUE;
                BOOL saved = SaveCurrentNote();
                g_bSilentMode = oldSilentMode;
                if (!saved) return FALSE;
            }
            return TRUE;

        case WM_ENDSESSION:
            if (wParam && g_currentNoteId != -1 && g_noteDirty && !IsNoteReadOnly(g_currentNoteId)) {
                BOOL oldSilentMode = g_bSilentMode;
                g_bSilentMode = TRUE;
                SaveCurrentNote();
                g_bSilentMode = oldSilentMode;
            }
            return 0;
       
        case WM_CLOSE: {
            if (g_currentNoteId != -1) {
                if (!EnsureCurrentNoteSaved(hwnd)) {
                    return 0;
                }
            }
            /* 先停掉回填线程再做 WAL 落盘，避免与后台写库并发导致 checkpoint 忙失败 */
            if (g_hBackfillStopEvent) {
                InterlockedIncrement(&g_backfillGeneration);
                SetEvent(g_hBackfillStopEvent);
                g_backfillShutdownTimedOut = !ReapBackfillThreads(TRUE);
                CloseHandle(g_hBackfillStopEvent);
                g_hBackfillStopEvent = NULL;
            }
            /* 退出前把 WAL 落盘：外部拷贝 db 主文件才不会丢内容 */
            if (g_db) sqlite3_exec(g_db, "PRAGMA wal_checkpoint(TRUNCATE);", NULL, NULL, NULL);
            FreeDbSelectItemData();
            DestroyWindow(hwnd);
            return 0;
        }
        
        case WM_DESTROY:
            /* 先注销接管的自定义 drop target 并释放保留的原生 IDropTarget 引用，
               否则 OLE 在窗口销毁后仍持有该对象（引用泄漏）。 */
            if (g_hEdit && IsWindow(g_hEdit)) {
                RevokeDragDrop(g_hEdit);
            }
            if (g_fileDropTarget.pNative) {
                g_fileDropTarget.pNative->lpVtbl->Release(g_fileDropTarget.pNative);
                g_fileDropTarget.pNative = NULL;
            }

            if (g_hFontMain) {
                DeleteObject(g_hFontMain);
                g_hFontMain = NULL;
            }
            if (g_hFontEdit) {
                DeleteObject(g_hFontEdit);
                g_hFontEdit = NULL;
            }

            if (g_hBackfillStopEvent) {
                InterlockedIncrement(&g_backfillGeneration);
                SetEvent(g_hBackfillStopEvent);
                g_backfillShutdownTimedOut = !ReapBackfillThreads(TRUE);
                CloseHandle(g_hBackfillStopEvent);
                g_hBackfillStopEvent = NULL;
            }

            CancelSearchDebounceTimer();
            free(g_noteItems);
            g_noteItems = NULL;
            g_noteItemCount = 0;
            g_noteItemCapacity = 0;
            KillTimer(hwnd, IDT_AUTOSAVE);
            KillTimer(hwnd, IDT_AUTOSAVE_RESET);
            KillTimer(hwnd, IDT_REFRESH_MARK);
            KillTimer(hwnd, IDT_DECRYPT_REHIGHLIGHT);
            KillTimer(hwnd, IDT_BRACKET_RECOLOR);

            PostQuitMessage(0);
            break;
            
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);

    }
    return 0;
}

// ==================== 公共函数 ====================
BOOL IsNoteReadOnly(int noteId) {
    const char *sql = "SELECT read_only FROM notes WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    int isReadOnly = 0;
    
    if (sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, noteId);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            isReadOnly = sqlite3_column_int(stmt, 0);
        }
        sqlite3_finalize(stmt);
    }
    return isReadOnly ? TRUE : FALSE;
}

BOOL IsNoteDeletable(int noteId) {
    if (IsNoteReadOnly(noteId)) {
        MessageBoxW(g_hMainWnd, L"该笔记为只读状态，无法删除。", L"提示", MB_ICONINFORMATION);
        return FALSE;
    }
    
    const char *sql = "SELECT encrypted FROM notes WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    int isEncrypted = 0;
    
    if (sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, noteId);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            isEncrypted = sqlite3_column_int(stmt, 0);
        }
        sqlite3_finalize(stmt);
    }
    
    if (isEncrypted) {
        MessageBoxW(g_hMainWnd, L"该笔记已加密，无法删除。\n请先解密后再删除。", L"提示", MB_ICONINFORMATION);
        return FALSE;
    }
    
    return TRUE;
}

/* 判定"空笔记"的 WHERE 条件。
   ⚠ 历史教训一：旧版用 `plain_text = ''` 作为空笔记判据，但 plain_text 只是从
   RTF 抽取的纯文本摘要，抽取失败/未刷新就是空串 —— 于是**正文完好**的笔记
   被当成空笔记永久 DELETE（数据毁灭事故根因）。
   ⚠ 历史教训二（2026-12-24 实测）：只凭"RTF 正文短于 250 字节"判空骨架同样
   会误删。实测空文档流出的 RTF 就有 198 字节，"先敲回车再写 5 个汉字"的真实
   笔记仅 244 字节，且首行为空时标题落回 '(无标题)'（见 SaveCurrentNote）——
   两条同时命中，重启后除当前加载的那条外全部被归档删除，用户侧表现为数据丢失。

   现在按正文是否真的没有可见文字来判定：
     · content 为 NULL / '' → RTF 正文本身缺失，必然是空笔记，可删；
     · content 是短 RTF 骨架 → 必须同时满足 plain_text 已回填（非 NULL）且去掉
       换行/空格/制表后为空，才允许删。plain_text 未回填的笔记一律不碰（保守），
       plain_text 有任何可见文字的笔记一律不删。 */
#define CLEAN_BLANK_WHERE \
    "(title = '(无标题)' OR title = '' OR title IS NULL) " \
    "AND (content IS NULL OR content = '' " \
    "     OR (content LIKE '{\\rtf%' AND LENGTH(content) < 250 " \
    "         AND plain_text IS NOT NULL " \
    "         AND TRIM(plain_text, char(13,10,32,9)) = '')) " \
    "AND encrypted = 0 " \
    "AND read_only = 0 " \
    "AND marked = 0"

void CleanBlankNotes(void) {
    if (!g_db) return;
    if (sqlite3_exec(g_db, "BEGIN TRANSACTION;", NULL, NULL, NULL) != SQLITE_OK) {
        return;  /* 事务开启失败（如数据库被锁），跳过清理 */
    }

    /* 当前正在编辑的笔记即使恰好符合空笔记条件也绝不删除，
       否则 g_currentNoteId / g_editBoundNoteId 会悬空、后续编辑无法落库。 */
    char whereSql[512];
    _snprintf_s(whereSql, sizeof(whereSql), _TRUNCATE,
                "%s AND id != %d", CLEAN_BLANK_WHERE, g_currentNoteId);

    /* 归档表不存在则建（老库没有），保证删除前总能留退路 */
    int rcHist = sqlite3_exec(g_db,
        "CREATE TABLE IF NOT EXISTS notes_history ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT, "
        "note_id INTEGER, title TEXT, content TEXT, saved_at TEXT);",
        NULL, NULL, NULL);
    if (rcHist != SQLITE_OK) {
        sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        return;     /* 归档表建不出来就不删，宁可不清理 */
    }

    /* 删除前先归档，留一条可恢复的退路；归档写不进去同样中止删除 */
    char archiveSql[768];
    _snprintf_s(archiveSql, sizeof(archiveSql), _TRUNCATE,
                "INSERT INTO notes_history (note_id, title, content, saved_at) "
                "SELECT id, title, content, CURRENT_TIMESTAMP FROM notes WHERE %s;",
                whereSql);
    rcHist = sqlite3_exec(g_db, archiveSql, NULL, NULL, NULL);
    if (rcHist != SQLITE_OK) {
        sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        return;
    }

    char deleteSql[768];
    _snprintf_s(deleteSql, sizeof(deleteSql), _TRUNCATE,
                "DELETE FROM notes WHERE %s;", whereSql);
    int rc1 = sqlite3_exec(g_db, deleteSql, NULL, NULL, NULL);
    int rc2 = sqlite3_exec(g_db,
        "DELETE FROM tags WHERE id NOT IN (SELECT DISTINCT tag_id FROM note_tags);",
        NULL, NULL, NULL);
    if (rc1 != SQLITE_OK || rc2 != SQLITE_OK) {
        sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        return;
    }
    /* COMMIT 失败必须回滚，否则事务保持打开，后续所有写库都会报
       "cannot start a transaction within a transaction" 而无法保存。 */
    if (sqlite3_exec(g_db, "COMMIT;", NULL, NULL, NULL) != SQLITE_OK) {
        sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
    }
}

void EnsureAtLeastOneNote(void) {
    if (!g_db) return;

    sqlite3_stmt *countStmt = NULL;
    int noteCount = 0;
    int prepareOk = 0;
    if (sqlite3_prepare_v2(g_db, "SELECT COUNT(*) FROM notes", -1, &countStmt, NULL) == SQLITE_OK) {
        prepareOk = 1;
        if (sqlite3_step(countStmt) == SQLITE_ROW) {
            noteCount = sqlite3_column_int(countStmt, 0);
        }
        sqlite3_finalize(countStmt);
    }

    if (prepareOk && noteCount == 0) {
        const char *sql = "INSERT INTO notes (title, content, created, modified) VALUES ('(无标题)', '', CURRENT_TIMESTAMP, CURRENT_TIMESTAMP);";
        sqlite3_exec(g_db, sql, NULL, NULL, NULL);
    }
}

LRESULT CALLBACK TagFilterSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    (void)uIdSubclass;
    (void)dwRefData;

    if (msg == WM_KEYDOWN && wParam == VK_DELETE) {
        int selIndex = SendMessage(hwnd, CB_GETCURSEL, 0, 0);
        if (selIndex > 0) {
            WCHAR tagName[128];
            GetWindowTextW(hwnd, tagName, 128);
            
            WCHAR msgText[256];
            wsprintfW(msgText, L"确定要删除标签 \"%s\" 吗？\n\n注意：该标签将从所有笔记中移除。", tagName);
            if (MessageBoxW(GetParent(hwnd), msgText, L"确认删除", MB_YESNO | MB_ICONWARNING) == IDYES) {
                if (!EnsureCurrentNoteSaved(GetParent(hwnd))) {
                    return 0;
                }

                char *tagUTF8 = WideToUTF8(tagName);
                BOOL deleteOk = FALSE;
                if (tagUTF8) {
                    const char *delSql = "DELETE FROM tags WHERE name = ?;";
                    sqlite3_stmt *delStmt = NULL;
                    if (sqlite3_prepare_v2(g_db, delSql, -1, &delStmt, NULL) == SQLITE_OK) {
                        sqlite3_bind_text(delStmt, 1, tagUTF8, -1, SQLITE_TRANSIENT);
                        deleteOk = sqlite3_step(delStmt) == SQLITE_DONE;
                        sqlite3_finalize(delStmt);
                    }
                    free(tagUTF8);
                }
                if (!deleteOk) {
                    MessageBoxW(GetParent(hwnd), L"无法删除标签，数据库写入失败。",
                                L"删除失败", MB_ICONERROR);
                    UpdateStatusBar(L"标签删除失败");
                    return 0;
                }
                
                if (g_currentNoteId != -1) {
                    const char *sqlTags = "SELECT t.name FROM tags t JOIN note_tags nt ON t.id = nt.tag_id WHERE nt.note_id = ? ORDER BY t.name;";
                    sqlite3_stmt *stmt = NULL;
                    if (sqlite3_prepare_v2(g_db, sqlTags, -1, &stmt, NULL) == SQLITE_OK) {
                        sqlite3_bind_int(stmt, 1, g_currentNoteId);
                        WCHAR tagsStr[512] = {0};
                        int first = 1;
                        while (sqlite3_step(stmt) == SQLITE_ROW) {
                            const char *tag = (const char*)sqlite3_column_text(stmt, 0);
                            WCHAR wtag[128];
                            UTF8ToWide(tag, wtag, 128);
                            size_t tagLen = wcslen(wtag);
                            size_t curLen = wcslen(tagsStr);
                            size_t need = tagLen + (first ? 0 : 1);
                            if (curLen + need >= 512) break;
                            if (!first) wcscat_s(tagsStr, 512, L",");
                            wcscat_s(tagsStr, 512, wtag);
                            first = 0;
                        }
                        SetWindowTextW(g_hTagEdit, tagsStr);
                        sqlite3_finalize(stmt);
                    }
                }
                
                UpdateTagFilterCombo();
                
                WCHAR keyword[SEARCH_KEYWORD_MAX], tagFilter[128];
                GetWindowTextW(g_hSearch, keyword, SEARCH_KEYWORD_MAX);
                if (GetWindowTextLengthW(g_hTagFilter) > 0) {
                    GetWindowTextW(g_hTagFilter, tagFilter, 128);
                } else {
                    wcscpy(tagFilter, L"所有笔记");
                }
                RefreshNoteList(keyword, tagFilter);
                
                UpdateStatusBar(L"标签已删除");
            }
        } else {
            MessageBoxW(GetParent(hwnd), L"不能删除\"所有笔记\"", L"提示", MB_OK);
        }
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK ListSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    (void)uIdSubclass;
    (void)dwRefData;

    if (msg == WM_SYSKEYDOWN && wParam == VK_LEFT && (GetKeyState(VK_MENU) & 0x8000)) {
        PostMessageW(g_hMainWnd, WM_INTLINK_BACK, 0, 0);
        return 0;
    }

    if (msg == WM_KEYDOWN && wParam == VK_DELETE) {
        int sel = List_GetSelectedIndex();
        if (sel != LB_ERR) {
            int noteId = List_GetItemId(sel);
            if (noteId != -1) {
                DeleteNoteById(noteId);
            }
        }
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

typedef BOOL (WINAPI *PFN_MiniDumpWriteDump)(
    HANDLE hProcess,
    DWORD ProcessId,
    HANDLE hFile,
    MINIDUMP_TYPE DumpType,
    PMINIDUMP_EXCEPTION_INFORMATION ExceptionParam,
    PMINIDUMP_USER_STREAM_INFORMATION UserStreamParam,
    PMINIDUMP_CALLBACK_INFORMATION CallbackParam
);

static BOOL WriteMiniDumpDynamic(EXCEPTION_POINTERS *pExceptionPointers, const WCHAR *dumpPath) {
    HMODULE hDbgHelp = LoadLibraryW(L"dbghelp.dll");
    if (!hDbgHelp) return FALSE;
    
    FARPROC proc = GetProcAddress(hDbgHelp, "MiniDumpWriteDump");
    PFN_MiniDumpWriteDump pFn = NULL;
    memcpy(&pFn, &proc, sizeof(pFn));
    if (!pFn) {
        FreeLibrary(hDbgHelp);
        return FALSE;
    }
    
    HANDLE hFile = CreateFileW(dumpPath, GENERIC_WRITE, 0, NULL,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        FreeLibrary(hDbgHelp);
        return FALSE;
    }
    
    MINIDUMP_EXCEPTION_INFORMATION mei;
    mei.ThreadId = GetCurrentThreadId();
    mei.ExceptionPointers = pExceptionPointers;
    mei.ClientPointers = FALSE;
    
    /* MiniDumpNormal 只写线程栈与模块信息，避免在异常上下文里转储大量内存
       （可能耗时数分钟甚至因磁盘满二次失败）。 */
    BOOL ok = pFn(GetCurrentProcess(), GetCurrentProcessId(),
                  hFile, MiniDumpNormal,
                  &mei, NULL, NULL);
    CloseHandle(hFile);
    FreeLibrary(hDbgHelp);
    return ok;
}

static LONG WINAPI SnowLiteUnhandledExceptionFilter(EXCEPTION_POINTERS *pExceptionPointers) {
    /* 崩溃处理中若 LoadLibrary/MiniDumpWriteDump 再次触发异常，防止递归进入本过滤器 */
    static volatile LONG s_inCrashHandler = 0;
    if (InterlockedIncrement(&s_inCrashHandler) > 1) return EXCEPTION_EXECUTE_HANDLER;

    WCHAR exeDir[MAX_PATH] = {0};
    GetModuleFileNameW(NULL, exeDir, MAX_PATH);
    WCHAR *slash = wcsrchr(exeDir, L'\\');
    if (slash) *slash = 0;
    
    WCHAR dumpPath[MAX_PATH] = {0};
    SYSTEMTIME st;
    GetLocalTime(&st);
    swprintf_s(dumpPath, _countof(dumpPath),
        L"%s\\crash_%04d%02d%02d_%02d%02d%02d.dmp", exeDir,
        st.wYear, st.wMonth, st.wDay,
        st.wHour, st.wMinute, st.wSecond);
    
    BOOL dumpSaved = WriteMiniDumpDynamic(pExceptionPointers, dumpPath);
    WCHAR msg[1024];
    if (dumpSaved) {
        swprintf_s(msg, _countof(msg),
            L"程序遇到严重错误即将退出。\n\n崩溃信息已保存到:\n%s\n\n请将此文件反馈给开发者。",
            dumpPath);
    } else {
        swprintf_s(msg, _countof(msg),
            L"程序遇到严重错误即将退出。\n\n无法写入崩溃信息文件:\n%s",
            dumpPath);
    }
    MessageBoxW(NULL, msg, L"SnowLite - 程序崩溃", MB_ICONERROR | MB_OK);
    
    return EXCEPTION_EXECUTE_HANDLER;
}

// ==================== WinMain ====================
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    (void)hPrevInstance;
    (void)lpCmdLine;

    {
        HDC hdcScr = GetDC(NULL);
        g_sysDpi = hdcScr ? GetDeviceCaps(hdcScr, LOGPIXELSY) : 96;
        if (hdcScr) ReleaseDC(NULL, hdcScr);
        if (g_sysDpi < 96 || g_sysDpi > 960) g_sysDpi = 96;
    }

    SetUnhandledExceptionFilter(SnowLiteUnhandledExceptionFilter);
    // OLE 拖放（RegisterDragDrop/接管编辑器 drop target）要求线程为 STA
    OleInitialize(NULL);
    HMODULE hRichEdit = LoadLibraryW(L"msftedit.dll");
    if (!hRichEdit) {
        hRichEdit = LoadLibraryW(L"riched20.dll");
        if (!hRichEdit) {
            MessageBoxW(NULL, L"无法加载 RichEdit 控件！", L"错误", MB_ICONERROR);
            return 0;
        }
    }
    
    HANDLE hMutex = CreateMutexW(NULL, TRUE, L"SnowLite_UniqueInstance_Mutex");
    if (!hMutex) {
        MessageBoxW(NULL, L"无法创建单实例互斥锁。",
                    L"错误", MB_ICONERROR);
        FreeLibrary(hRichEdit);
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND hExistingWnd = FindWindowW(L"SnowLiteClass", NULL);
        if (hExistingWnd) {
            if (IsIconic(hExistingWnd)) {
                ShowWindow(hExistingWnd, SW_RESTORE);
            }
            SetForegroundWindow(hExistingWnd);
            BringWindowToTop(hExistingWnd);
        }
        CloseHandle(hMutex);
        FreeLibrary(hRichEdit);
        return 0;
    }
    
    INITCOMMONCONTROLSEX icc = {sizeof(INITCOMMONCONTROLSEX), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);

    srand((unsigned int)time(NULL));
    {
        WCHAR exePath[MAX_PATH];
        GetModuleFileNameW(NULL, exePath, MAX_PATH);
        WCHAR *lastSlash = wcsrchr(exePath, L'\\');
        WCHAR exeDir[MAX_PATH] = {0};
        if (lastSlash) {
            int dirLen = (int)(lastSlash - exePath);
            wcsncpy(exeDir, exePath, dirLen);
            exeDir[dirLen] = 0;
        } else {
            wcscpy(exeDir, L".");
        }
        WCHAR dbDir[MAX_PATH];
        swprintf_s(dbDir, _countof(dbDir), L"%s\\databases", exeDir);
        
        if (wcslen(exeDir) + wcslen(L"\\databases\\SnowLite.db") >= MAX_PATH) {
            MessageBoxW(NULL, L"程序所在路径过长，无法创建数据库文件。", L"路径错误", MB_ICONERROR);
            CloseHandle(hMutex);
            FreeLibrary(hRichEdit);
            return 1;
        }
        
        CreateDirectoryW(dbDir, NULL);
        swprintf_s(g_currentDbPath, _countof(g_currentDbPath), L"%s\\databases\\SnowLite.db", exeDir);
    }
    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"SnowLiteClass";
    wc.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(100));
    wc.hIconSm = LoadIcon(hInstance, MAKEINTRESOURCE(100));
    
    if (!RegisterClassExW(&wc)) {
        MessageBoxW(NULL, L"窗口类注册失败", L"错误", MB_ICONERROR);
        CloseHandle(hMutex);
        FreeLibrary(hRichEdit);
        return 0;
    }

    int mainW = DPIS(1200), mainH = DPIS(700);
    int screenHeight = GetSystemMetrics(SM_CYSCREEN);
    int x = (GetSystemMetrics(SM_CXSCREEN) - mainW) / 2;
    int y = (screenHeight - mainH) / 2 - DPIS(20);

    HWND hwnd = CreateWindowExW(0, L"SnowLiteClass", L"SnowLite - 轻雪笔记",
                                WS_OVERLAPPEDWINDOW,
                                x, y, mainW, mainH,
                                NULL, NULL, hInstance, NULL);
    if (!hwnd) {
        MessageBoxW(NULL, L"窗口创建失败", L"错误", MB_ICONERROR);
        UnregisterClassW(L"SnowLiteClass", hInstance);
        CloseHandle(hMutex);
        FreeLibrary(hRichEdit);
        return 0;
    }
    
    HICON hAppIcon = LoadIcon(hInstance, MAKEINTRESOURCE(1));
    if (hAppIcon) {
        SendMessage(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hAppIcon);
        SendMessage(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hAppIcon);
    }

    g_hMainWnd = hwnd;

    CenterWindow(hwnd);
    InitDatabase();

    CleanBlankNotes();
    EnsureAtLeastOneNote();
    RefreshNoteList(L"", L"所有笔记");
    {
        int initCount = List_GetCount();
        if (initCount > 0) {
            List_SetSelected(0);
            int firstId = List_GetItemId(0);
            if (firstId != -1) {
                LoadNoteContent(firstId);
            }
        }
        CancelSearchDebounceTimer();
    }

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);
    SetWindowPos(hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED);

    {
        int initCount = List_GetCount();
        if (initCount == 1) {
            WCHAR displayText[512];
            if (List_GetItemText(0, displayText) && wcscmp(displayText, L"(无标题)") == 0) {
                SetFocus(g_hEdit);
            } else {
                SetFocus(g_hSearch);
            }
        } else {
            SetFocus(g_hSearch);
        }
    }

    ACCEL accel[] = {
        { FVIRTKEY | FCONTROL, 'N', ID_MENU_NEW },
        { FVIRTKEY | FCONTROL, 'S', ID_MENU_SAVE },
        { FVIRTKEY | FCONTROL, 'B', ID_FORMAT_BOLD },
        { FVIRTKEY | FCONTROL, '8', ID_FIND_NEXT },
        { FVIRTKEY | FCONTROL, '7', ID_FIND_PREV },
        { FVIRTKEY | FCONTROL, VK_DELETE, ID_MENU_DELETE },
        { FVIRTKEY | FCONTROL | FALT, 'F', ID_FORMAT_FONT },
        { FVIRTKEY | FCONTROL | FSHIFT, 'C', ID_FORMAT_COLOR },
        { FVIRTKEY | FCONTROL | FSHIFT, 'H', ID_FORMAT_HIGHLIGHT },
        { FVIRTKEY | FCONTROL, VK_OEM_1, ID_INSERT_DATE },
        { FVIRTKEY | FCONTROL | FSHIFT, 'P', ID_FORMAT_SUPERSCRIPT },
        { FVIRTKEY | FCONTROL | FSHIFT, 'D', ID_FORMAT_SUBSCRIPT },
        { FVIRTKEY | FCONTROL | FSHIFT, 'L', ID_FORMAT_BULLET_LIST },
        { FVIRTKEY, VK_F1, ID_MENU_HELP },
    };
    g_hAccel = CreateAcceleratorTableW(accel, sizeof(accel) / sizeof(accel[0]));

    MSG msg = {0};
    int getMessageResult;
    while ((getMessageResult = GetMessageW(&msg, NULL, 0, 0)) > 0) {
        if (!TranslateAcceleratorW(hwnd, g_hAccel, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    int exitCode = (getMessageResult == 0) ? (int)msg.wParam : 1;
    if (getMessageResult == -1) {
        MessageBoxW(NULL, L"主消息循环发生错误，程序将退出。",
                    L"SnowLite", MB_ICONERROR);
    }

    if (g_db) sqlite3_close(g_db);
    if (g_hAccel) DestroyAcceleratorTable(g_hAccel);
    
    if (g_hMainWnd) {
        CancelSearchDebounceTimer();
        KillTimer(g_hMainWnd, IDT_AUTOSAVE);
        KillTimer(g_hMainWnd, IDT_AUTOSAVE_RESET);
        KillTimer(g_hMainWnd, IDT_REFRESH_MARK);
        KillTimer(g_hMainWnd, IDT_DECRYPT_REHIGHLIGHT);
    }
    
    UnregisterClassW(L"SnowLitePasswordDlg", GetModuleHandle(NULL));
    UnregisterClassW(L"AliasInputDlg", GetModuleHandle(NULL));
    UnregisterClassW(L"TableInputDlg", GetModuleHandle(NULL));
    UnregisterClassW(L"SnowLiteClass", hInstance);
    
    CloseHandle(hMutex);
    if (hRichEdit && !g_backfillShutdownTimedOut) {
        FreeLibrary(hRichEdit);
    }
    return exitCode;
}

// ==================== 右键文件名另存文件功能 ====================

static BOOL GetExeDirForSave(WCHAR *exeDir, int exeDirCch) {
    if (!exeDir || exeDirCch <= 0) return FALSE;
    if (!GetModuleFileNameW(NULL, exeDir, exeDirCch)) return FALSE;
    WCHAR *lastSlash = wcsrchr(exeDir, L'\\');
    if (!lastSlash) return FALSE;
    *lastSlash = 0;
    return TRUE;
}

void SaveFileAsFromLine(const WCHAR *line) {
    WCHAR display[MAX_PATH * 2] = {0};
    WCHAR field[MAX_PATH * 2] = {0};
    /* 显示名/域指令名最长可到 MAX_PATH*2-1（IsValidFileName 不限长度），
       fileName 不能只用 MAX_PATH：wcscpy_s 源更长会触发约束处理直接终止进程。 */
    WCHAR fileName[MAX_PATH * 2] = {0};
    WCHAR exeDir[MAX_PATH] = {0};
    WCHAR srcPath[MAX_PATH * 3] = {0};
    WCHAR saveFileName[MAX_PATH * 2] = {0};
    HANDLE rootHandle = INVALID_HANDLE_VALUE;
    HANDLE subDirHandle = INVALID_HANDLE_VALUE;
    HANDLE fileHandle = INVALID_HANDLE_VALUE;

    /* 域驱动取名（显示名优先、域指令名回退），不再依赖 "»" 后的空格 */
    if (!ResolveAttachmentNamesFromMenu(line, display, _countof(display),
                                        field, _countof(field))) {
        MessageBoxW(g_hMainWnd,
                    L"这一行没有附件链接。\n\n"
                    L"如果这是旧版手写的 \">> 文件名\" 行，请改用「打开文件」。",
                    L"无法另存", MB_ICONWARNING);
        return;
    }

    if (!GetExeDirForSave(exeDir, MAX_PATH)) {
        MessageBoxW(g_hMainWnd, L"无法获取程序目录", L"错误", MB_ICONERROR);
        return;
    }

    /* 先确定源文件真实存在，再弹保存对话框 —— 否则用户选完路径才被告知文件不存在。
       候选顺序与"打开"一致：同目录显示名 → 域指令原路径 → 根目录显示名。 */
    {
        WCHAR cand[ATTACH_CAND_MAX][ATTACH_REL_MAX_CCH];
        int candCount = BuildAttachmentCandidates(display[0] ? display : NULL,
                                                  field[0] ? field : NULL,
                                                  cand, ATTACH_CAND_MAX);
        BOOL srcOk = FALSE;
        for (int i = 0; i < candCount && !srcOk; i++) {
            srcOk = OpenValidatedAttachmentFile(
                exeDir, cand[i], srcPath, _countof(srcPath),
                &rootHandle, &subDirHandle, &fileHandle);
            if (srcOk) {
                wcscpy_s(fileName, _countof(fileName),
                         AttachmentRelFileName(cand[i]));
            }
        }
        if (!srcOk) {
            WCHAR msg[900];
            if (display[0] && field[0] && wcscmp(display, field) != 0) {
                _snwprintf_s(msg, _countof(msg), _TRUNCATE,
                             L"在 files 目录中找不到：\n  显示名：%ls\n  链接路径：%ls\n\n"
                             L"文件可能已被移出 files 目录，或文件名与实际文件不一致。",
                             display, field);
            } else {
                _snwprintf_s(msg, _countof(msg), _TRUNCATE,
                             L"文件 \"%ls\" 不存在或已被移动。",
                             display[0] ? display : field);
            }
            msg[_countof(msg) - 1] = L'\0';
            MessageBoxW(g_hMainWnd, msg, L"文件不存在", MB_ICONWARNING);
            return;
        }
    }

    OPENFILENAMEW ofn = {0};
    wcscpy_s(saveFileName, _countof(saveFileName), fileName);
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hMainWnd;
    ofn.lpstrFilter = L"所有文件\0*.*\0";
    ofn.lpstrFile = saveFileName;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = L"另存文件到...";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;

    if (!GetSaveFileNameW(&ofn)) {
        CloseAttachmentHandles(rootHandle, subDirHandle, fileHandle);
        return;
    }

    if (!CopyFileW(srcPath, saveFileName, FALSE)) {
        DWORD error = GetLastError();
        CloseAttachmentHandles(rootHandle, subDirHandle, fileHandle);
        WCHAR msg[512];
        swprintf_s(msg, _countof(msg), L"复制文件失败，错误码: %lu", error);
        MessageBoxW(g_hMainWnd, msg, L"复制失败", MB_ICONERROR);
        return;
    }
    CloseAttachmentHandles(rootHandle, subDirHandle, fileHandle);

    WCHAR msg[MAX_PATH * 2 + 64];
    _snwprintf_s(msg, _countof(msg), _TRUNCATE,
                 L"文件 \"%ls\" 已另存成功", fileName);
    MessageBoxW(g_hMainWnd, msg, L"保存成功", MB_ICONINFORMATION);
    UpdateStatusBar(L"文件另存成功");
}

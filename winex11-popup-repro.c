/*
 * winex11 popup-window management reproducer
 *
 * winex11.drv treats a WS_POPUP window that also carries WS_SYSMENU as a
 * captioned window and hands it to the window manager (is_window_managed() in
 * dlls/winex11.drv/window.c). Toolkits build menus, autocomplete lists,
 * tooltips and their drop shadows as WS_POPUP|WS_SYSMENU, often with
 * WS_EX_TOOLWINDOW and/or WS_EX_LAYERED. When such a window is mapped at a
 * negative x, a window manager that keeps windows on-screen (KWin, Mutter)
 * moves it; the toolkit then sees its own chrome move and dismisses the popup.
 *
 * Native Windows never gives the window manager ownership of a captionless
 * popup, and winex11's own get_mwm_decorations_for_style() already returns 0
 * decorations for WS_EX_TOOLWINDOW and WS_EX_LAYERED windows.
 *
 * Each case creates a 14x14 popup at x=-13 (one pixel on-screen), shows it
 * with SW_SHOWNOACTIVATE, and reports the x that GetWindowRect() returns once
 * the window manager has had a chance to move it. A second probe moves the
 * mapped window to x=-13 with SWP_NOACTIVATE and reports that result too.
 *
 * Build (64-bit):
 *   x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o winex11-popup-repro.exe \
 *       winex11-popup-repro.c -luser32
 *
 * Run under Wine on a desktop with a window manager:
 *   wine winex11-popup-repro.exe [--only CASE] [--hold MILLISECONDS]
 *
 * Expected on native Windows and on patched winex11:
 *   A, B, C and E stay at x=-13; D is still managed and is moved by the WM.
 * Expected on stock winex11 with an on-screen-enforcing WM:
 *   A, B, D and E are moved to x=0; C stays at x=-13.
 */

#define WINVER 0x0601
#define _WIN32_WINNT 0x0601

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct test_case
{
    const char *name;
    const wchar_t *title;
    const char *description;
    DWORD style;
    DWORD ex_style;
};

static const struct test_case test_cases[] =
{
    { "A", L"winex11-popup-case-A",
      "WS_POPUP|WS_SYSMENU, WS_EX_TOOLWINDOW",
      WS_POPUP | WS_SYSMENU, WS_EX_TOOLWINDOW },
    { "B", L"winex11-popup-case-B",
      "WS_POPUP|WS_SYSMENU, WS_EX_LAYERED",
      WS_POPUP | WS_SYSMENU, WS_EX_LAYERED },
    { "C", L"winex11-popup-case-C",
      "WS_POPUP, WS_EX_TOOLWINDOW (control: never managed)",
      WS_POPUP, WS_EX_TOOLWINDOW },
    { "D", L"winex11-popup-case-D",
      "WS_POPUP|WS_SYSMENU, no ex-style (still managed)",
      WS_POPUP | WS_SYSMENU, 0 },
    { "E", L"winex11-popup-case-E",
      "WS_POPUP|WS_SYSMENU|WS_MINIMIZEBOX, WS_EX_TOOLWINDOW|WS_EX_TOPMOST",
      WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX,
      WS_EX_TOOLWINDOW | WS_EX_TOPMOST },
};

static const wchar_t class_name[] = L"winex11-popup-repro";

static LRESULT CALLBACK window_proc( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam )
{
    switch (msg)
    {
    case WM_ERASEBKGND:
        return 1;
    default:
        return DefWindowProcW( hwnd, msg, wparam, lparam );
    }
}

static void pump_messages( DWORD milliseconds )
{
    DWORD end = GetTickCount() + milliseconds;
    MSG msg;

    while ((int)(GetTickCount() - end) < 0)
    {
        while (PeekMessageW( &msg, NULL, 0, 0, PM_REMOVE ))
        {
            TranslateMessage( &msg );
            DispatchMessageW( &msg );
        }
        Sleep( 5 );
    }
}

/* Wine exports this from ntdll; on Windows the lookup fails and we say so. */
static const char *wine_version(void)
{
    HMODULE ntdll = GetModuleHandleW( L"ntdll.dll" );
    const char *(CDECL *get_version)(void);

    if (!ntdll) return NULL;
    get_version = (void *)GetProcAddress( ntdll, "wine_get_version" );
    return get_version ? get_version() : NULL;
}

static int run_case( const struct test_case *test, DWORD hold )
{
    HWND hwnd;
    RECT rect;
    LONG map_x, move_x;

    hwnd = CreateWindowExW( test->ex_style, class_name, test->title, test->style,
                            -13, 200, 14, 14, NULL, NULL, GetModuleHandleW( NULL ), NULL );
    if (!hwnd)
    {
        printf( "case %s: CreateWindowExW failed, error %lu\n", test->name, GetLastError() );
        return 1;
    }

    /* WS_EX_LAYERED windows are only mapped once their attributes are set */
    if (test->ex_style & WS_EX_LAYERED) SetLayeredWindowAttributes( hwnd, 0, 255, LWA_ALPHA );

    /* SW_SHOWNOACTIVATE, as toolkits use for popups: winex11 manages an
     * activated window regardless of its styles. */
    ShowWindow( hwnd, SW_SHOWNOACTIVATE );
    pump_messages( 1200 );

    GetWindowRect( hwnd, &rect );
    map_x = rect.left;

    SetWindowPos( hwnd, NULL, -13, 300, 14, 14, SWP_NOZORDER | SWP_NOACTIVATE );
    pump_messages( 600 );
    GetWindowRect( hwnd, &rect );
    move_x = rect.left;

    printf( "case %s: %s\n", test->name, test->description );
    printf( "         style 0x%08lx ex_style 0x%08lx visible %s\n",
            (unsigned long)GetWindowLongPtrW( hwnd, GWL_STYLE ),
            (unsigned long)GetWindowLongPtrW( hwnd, GWL_EXSTYLE ),
            IsWindowVisible( hwnd ) ? "yes" : "no" );
    printf( "         requested x=-13: at map x=%ld (%s), after SetWindowPos x=%ld (%s)\n",
            (long)map_x, map_x == -13 ? "kept" : "moved",
            (long)move_x, move_x == -13 ? "kept" : "moved" );
    printf( "         native Windows: stays at x=-13\n" );

    if (hold) pump_messages( hold );
    DestroyWindow( hwnd );
    pump_messages( 100 );
    return map_x != -13;
}

int main( int argc, char **argv )
{
    const char *only = NULL;
    const char *version;
    DWORD hold = 0;
    WNDCLASSEXW wc = { 0 };
    int i, moved = 0, ran = 0;

    setvbuf( stdout, NULL, _IONBF, 0 );

    for (i = 1; i < argc; i++)
    {
        if (!strcmp( argv[i], "--only" ) && i + 1 < argc) only = argv[++i];
        else if (!strcmp( argv[i], "--hold" ) && i + 1 < argc) hold = strtoul( argv[++i], NULL, 10 );
        else
        {
            printf( "usage: %s [--only CASE] [--hold MILLISECONDS]\n", argv[0] );
            return 2;
        }
    }

    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = window_proc;
    wc.hInstance = GetModuleHandleW( NULL );
    wc.hCursor = LoadCursorW( NULL, (const wchar_t *)IDC_ARROW );
    wc.lpszClassName = class_name;
    if (!RegisterClassExW( &wc ))
    {
        printf( "RegisterClassExW failed, error %lu\n", GetLastError() );
        return 2;
    }

    version = wine_version();
    printf( "winex11 popup management reproducer\n" );
    printf( "runtime: %s\n\n", version ? version : "native Windows" );

    for (i = 0; i < (int)(sizeof(test_cases) / sizeof(test_cases[0])); i++)
    {
        if (only && strcmp( only, test_cases[i].name )) continue;
        moved += run_case( &test_cases[i], hold );
        ran++;
        printf( "\n" );
    }

    if (!ran) printf( "no case matched --only %s\n", only );
    else printf( "%d of %d popup(s) were moved away from x=-13 by the window manager\n", moved, ran );

    UnregisterClassW( class_name, GetModuleHandleW( NULL ) );
    return 0;
}

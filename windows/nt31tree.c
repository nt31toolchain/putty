/*
 * nt31tree.c: a replacement for the tree view control, for a system
 * whose comctl32.dll does not have it (Windows NT 3.1). It has only the
 * messages that the configuration dialog uses: the tree is a list box
 * with all items shown, indented by their depth, and a change of the
 * selection sends TVN_SELCHANGED to the parent.
 */

#include "putty.h"

#ifdef __NT31_SDK__

#include <commctrl.h>

static WNDPROC listbox_procedure;

static LRESULT list(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
#ifdef STRICT
    return CallWindowProc(listbox_procedure, hwnd, msg, wParam, lParam);
#else
    /* The SDK of Windows NT 3.1 declares the parameter as FARPROC. */
    return CallWindowProc((FARPROC)listbox_procedure, hwnd, msg,
                          wParam, lParam);
#endif
}

struct node {
    struct node *parent;
    int depth;
    LPARAM lParam;
    char *text;
};

static struct node *node_at(HWND hwnd, LRESULT index)
{
    LRESULT data;
    if (index < 0)
        return NULL;
    data = list(hwnd, LB_GETITEMDATA, index, 0);
    return data == LB_ERR ? NULL : (struct node *)data;
}

static int index_of(HWND hwnd, const struct node *node)
{
    int count = (int)list(hwnd, LB_GETCOUNT, 0, 0), i;
    for (i = 0; i < count; i++)
        if (node_at(hwnd, i) == node)
            return i;
    return -1;
}

static int end_of_subtree(HWND hwnd, int index)
{
    int count = (int)list(hwnd, LB_GETCOUNT, 0, 0);
    int depth = node_at(hwnd, index)->depth;
    while (++index < count && node_at(hwnd, index)->depth > depth)
        ;
    return index;
}

static HTREEITEM insert_item(HWND hwnd, const TVINSERTSTRUCT *ins)
{
    struct node *parent = (struct node *)ins->hParent;
    struct node *node;
    char *row;
    int index;

    if (parent == (struct node *)TVI_ROOT)
        parent = NULL;
    if (ins->hInsertAfter == TVI_FIRST)
        index = parent ? index_of(hwnd, parent) + 1 : 0;
    else if (ins->hInsertAfter && ins->hInsertAfter != TVI_LAST &&
             ins->hInsertAfter != TVI_SORT)
        index = end_of_subtree(
            hwnd, index_of(hwnd, (struct node *)ins->hInsertAfter));
    else if (parent)
        index = end_of_subtree(hwnd, index_of(hwnd, parent));
    else
        index = (int)list(hwnd, LB_GETCOUNT, 0, 0);

    node = snew(struct node);
    node->parent = parent;
    node->depth = parent ? parent->depth + 1 : 0;
    node->lParam = (ins->item.mask & TVIF_PARAM) ? ins->item.lParam : 0;
    node->text = dupstr((ins->item.mask & TVIF_TEXT) ?
                        ins->item.pszText : "");
    row = dupprintf("%*s%s", node->depth * 3, "", node->text);
    list(hwnd, LB_INSERTSTRING, index, (LPARAM)row);
    list(hwnd, LB_SETITEMDATA, index, (LPARAM)node);
    sfree(row);
    return (HTREEITEM)node;
}

static void get_item(const struct node *node, TVITEM *item)
{
    if (item->mask & TVIF_PARAM)
        item->lParam = node->lParam;
    if ((item->mask & TVIF_TEXT) && item->cchTextMax > 0) {
        strncpy(item->pszText, node->text, item->cchTextMax - 1);
        item->pszText[item->cchTextMax - 1] = '\0';
    }
}

static void notify_selection(HWND hwnd, LRESULT before)
{
    LRESULT after = list(hwnd, LB_GETCURSEL, 0, 0);
    struct node *node = node_at(hwnd, after);
    NMTREEVIEW change;

    if (after == before || !node)
        return;
    memset(&change, 0, sizeof(change));
    change.hdr.hwndFrom = hwnd;
    change.hdr.idFrom = GetDlgCtrlID(hwnd);
    change.hdr.code = TVN_SELCHANGED;
    change.itemNew.mask = TVIF_HANDLE | TVIF_PARAM;
    change.itemNew.hItem = (HTREEITEM)node;
    change.itemNew.lParam = node->lParam;
    SendMessage(GetParent(hwnd), WM_NOTIFY, change.hdr.idFrom,
                (LPARAM)&change);
}

static LRESULT CALLBACK tree_view_procedure(HWND hwnd, UINT msg,
                                            WPARAM wParam, LPARAM lParam)
{
    struct node *node = (struct node *)lParam;
    LRESULT selection, result;
    int count, i;

    switch (msg) {
      case WM_NCCREATE: {
        CREATESTRUCT *cs = (CREATESTRUCT *)lParam;
        cs->style = (cs->style & 0xFFFF0000) | WS_VSCROLL |
            LBS_NOINTEGRALHEIGHT;
        SetWindowLong(hwnd, GWL_STYLE, cs->style);
        break;
      }
      case WM_DESTROY:
        count = (int)list(hwnd, LB_GETCOUNT, 0, 0);
        for (i = 0; i < count; i++) {
            node = node_at(hwnd, i);
            sfree(node->text);
            sfree(node);
        }
        list(hwnd, LB_RESETCONTENT, 0, 0);
        break;
      case WM_LBUTTONDOWN:
      case WM_KEYDOWN:
        selection = list(hwnd, LB_GETCURSEL, 0, 0);
        result = list(hwnd, msg, wParam, lParam);
        notify_selection(hwnd, selection);
        return result;
      case TVM_INSERTITEM:
        return (LRESULT)insert_item(hwnd, (const TVINSERTSTRUCT *)lParam);
      case TVM_GETITEM: {
        TVITEM *item = (TVITEM *)lParam;
        node = (struct node *)item->hItem;
        if (index_of(hwnd, node) < 0)
            return false;
        get_item(node, item);
        return true;
      }
      case TVM_GETNEXTITEM:
        if (wParam == TVGN_CARET)
            return (LRESULT)node_at(hwnd, list(hwnd, LB_GETCURSEL, 0, 0));
        if (wParam == TVGN_ROOT)
            return (LRESULT)node_at(hwnd, 0);
        if (wParam == TVGN_PARENT)
            return node ? (LRESULT)node->parent : 0;
        return 0;
      case TVM_SELECTITEM:
        if (wParam != TVGN_CARET)
            return false;
        selection = list(hwnd, LB_GETCURSEL, 0, 0);
        list(hwnd, LB_SETCURSEL, node ? index_of(hwnd, node) : -1, 0);
        notify_selection(hwnd, selection);
        return true;
      case TVM_GETCOUNT:
        return list(hwnd, LB_GETCOUNT, 0, 0);
      case TVM_EXPAND:
        return true;
    }
    if (msg >= TV_FIRST && msg < TV_FIRST + 0x100)
        return 0;
    return list(hwnd, msg, wParam, lParam);
}

void register_nt31_tree_view(void)
{
    WNDCLASS wc;
    if (GetClassInfo(NULL, WC_TREEVIEW, &wc) ||
        !GetClassInfo(NULL, "LISTBOX", &wc))
        return;
    listbox_procedure = wc.lpfnWndProc;
    wc.lpfnWndProc = tree_view_procedure;
    wc.hInstance = GetModuleHandle(NULL);
    wc.lpszClassName = WC_TREEVIEW;
    RegisterClass(&wc);
}

#endif

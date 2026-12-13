#ifndef _MUI_CLASSES_POPFRIMAGE_H
#define _MUI_CLASSES_POPFRIMAGE_H

/* MUI 4 and 5 edit a frame together with the background inside it.
 * MUI 5 keeps both classes private (its SDK names them only); settings
 * classes such as TheBar.mcp and Calendar.mcp create Popfrimage objects
 * with the public Framedisplay and Imagedisplay specification attributes. */

#define MUIC_Frimagedisplay "Frimagedisplay.mui"
#define MUIC_Popfrimage     "Popfrimage.mui"

#define MUIB_Popfrimage     (MUIB_ZUNE | 0x00004600)
#define MUIM_Popfrimage_OpenWindow  (MUIB_Popfrimage | 0x00000000) /* PRIV */
#define MUIM_Popfrimage_CloseWindow (MUIB_Popfrimage | 0x00000001) /* PRIV */

struct MUIP_Popfrimage_CloseWindow /* PRIV */
{                                   /* PRIV */
    STACKED ULONG MethodID;         /* PRIV */
    STACKED IPTR ok;                /* PRIV */
};                                  /* PRIV */

extern const struct __MUIBuiltinClass _MUI_Frimagedisplay_desc;  /* PRIV */
extern const struct __MUIBuiltinClass _MUI_Popfrimage_desc;      /* PRIV */

#endif /* _MUI_CLASSES_POPFRIMAGE_H */

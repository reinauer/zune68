#ifndef _MUI_CLASSES_SLAVE_H
#define _MUI_CLASSES_SLAVE_H

/*** Name *******************************************************************/
#define MUIC_Slave "Slave.mui"

/*** Methods ****************************************************************/
#define MUIM_Slave_Cleanup          0x80425e72 /* V20 */
#define MUIM_Slave_Dispatch         0x8042361f /* V20 */
#define MUIM_Slave_Error            0x8042e544 /* V20 */
#define MUIM_Slave_Setup            0x80429faa /* V20 */
#define MUIM_Slave_SignalsReceived  0x8042d21a /* V20 */
struct MUIP_Slave_Cleanup         { STACKED ULONG MethodID; };
struct MUIP_Slave_Dispatch        { STACKED ULONG MethodID; STACKED ULONG flags; STACKED LONG count; /* ... */ };
struct MUIP_Slave_Error           { STACKED ULONG MethodID; STACKED Msg FailedDispatch; /* ... */ };
struct MUIP_Slave_Setup           { STACKED ULONG MethodID; };
struct MUIP_Slave_SignalsReceived { STACKED ULONG MethodID; STACKED ULONG sigmask; };

/* MUIM_Slave_Dispatch flags */
#define MUIF_Slave_Delegate_ForceSlave (1<<0)

/*** Attributes *************************************************************/
#define MUIA_Slave_Application      0x80427767 /* V20 i.. Object *     */
#define MUIA_Slave_Class            0x80420f8c /* V20 i.. struct IClass * */
#define MUIA_Slave_Object           0x804202ab /* V20 i.. Object *     */

#define MUIM_Slave_RunMain (MUIB_ZUNE | 0x00004700) /* PRIV */

extern const struct __MUIBuiltinClass _MUI_Slave_desc; /* PRIV */

#endif /* _MUI_CLASSES_SLAVE_H */

#include "xparameters.h"
#include "xil_printf.h"
#include "xil_io.h"
#include "xintc.h"
#include "xil_exception.h"
#include "xuartlite_l.h"

#define RTC_BASEADDR    XPAR_RTC_IP_0_S00_AXI_BASEADDR

#ifdef XPAR_INTC_0_DEVICE_ID
#define INTC_DEVICE_ID  XPAR_INTC_0_DEVICE_ID
#else
#define INTC_DEVICE_ID  XPAR_MICROBLAZE_0_AXI_INTC_DEVICE_ID
#endif

#ifdef XPAR_MICROBLAZE_0_AXI_INTC_RTC_IP_0_IRQ_INTR
#define RTC_IRQ_ID      XPAR_MICROBLAZE_0_AXI_INTC_RTC_IP_0_IRQ_INTR
#else
#define RTC_IRQ_ID      0U
#endif

#define RTC_REG_CTRL      0x00U
#define RTC_REG_STATUS    0x04U
#define RTC_REG_SET_TIME  0x08U
#define RTC_REG_SET_DATE  0x0CU
#define RTC_REG_CUR_TIME  0x10U
#define RTC_REG_CUR_DATE  0x14U
#define RTC_REG_DIVISOR   0x18U
#define RTC_REG_SUBSEC    0x1CU

#define RTC_CTRL_EN       (1U << 0)
#define RTC_CTRL_IRQ_EN   (1U << 1)
#define RTC_CTRL_LOAD     (1U << 2)

#define RTC_STATUS_IRQ    (1U << 0)

#define CLK_FREQ_HZ       100000000U

typedef struct {
    u32 hour, min, sec;
    u32 day, month, year;
} RtcDateTime;

static XIntc InterruptController;
static volatile int g_tick_flag = 0;
static volatile u32 g_irq_count = 0;
static u32 g_ctrl_shadow = RTC_CTRL_EN | RTC_CTRL_IRQ_EN;

static void RTC_ClearIrq(void) {
    Xil_Out32(RTC_BASEADDR + RTC_REG_STATUS, RTC_STATUS_IRQ);
}

static void RTC_ReadTimeDate(RtcDateTime *dt) {
    u32 t1, d1, t2;
    do {
        t1 = Xil_In32(RTC_BASEADDR + RTC_REG_CUR_TIME);
        d1 = Xil_In32(RTC_BASEADDR + RTC_REG_CUR_DATE);
        t2 = Xil_In32(RTC_BASEADDR + RTC_REG_CUR_TIME);
    } while (t1 != t2);

    dt->sec   = (t1 >> 0)  & 0x3FU;
    dt->min   = (t1 >> 8)  & 0x3FU;
    dt->hour  = (t1 >> 16) & 0x1FU;

    dt->day   = (d1 >> 0)  & 0x1FU;
    dt->month = (d1 >> 8)  & 0x0FU;
    dt->year  = (d1 >> 16) & 0xFFFU;
}

static void RTC_LoadTimeDate(const RtcDateTime *dt) {
    u32 time_val = ((dt->hour & 0x1FU) << 16) |
                   ((dt->min  & 0x3FU) << 8)  |
                   (dt->sec   & 0x3FU);
    u32 date_val = ((dt->year  & 0xFFFU) << 16) |
                   ((dt->month & 0x0FU)  << 8)  |
                   (dt->day    & 0x1FU);

    Xil_Out32(RTC_BASEADDR + RTC_REG_SET_TIME, time_val);
    Xil_Out32(RTC_BASEADDR + RTC_REG_SET_DATE, date_val);
    Xil_Out32(RTC_BASEADDR + RTC_REG_CTRL, g_ctrl_shadow | RTC_CTRL_LOAD);
}

static void RtcInterruptHandler(void *CallBackRef) {
    (void)CallBackRef;
    RTC_ClearIrq();
    g_irq_count++;
    g_tick_flag = 1;
}

static int InitInterruptSystem(XIntc *IntcPtr) {
    int status;

    status = XIntc_Initialize(IntcPtr, INTC_DEVICE_ID);
    if (status != XST_SUCCESS) return XST_FAILURE;

    status = XIntc_Connect(IntcPtr, RTC_IRQ_ID,
                           (XInterruptHandler)RtcInterruptHandler, (void *)0);
    if (status != XST_SUCCESS) return XST_FAILURE;

    status = XIntc_Start(IntcPtr, XIN_REAL_MODE);
    if (status != XST_SUCCESS) return XST_FAILURE;

    XIntc_Enable(IntcPtr, RTC_IRQ_ID);

    Xil_ExceptionInit();
    Xil_ExceptionRegisterHandler(XIL_EXCEPTION_ID_INT,
                                 (Xil_ExceptionHandler)XIntc_InterruptHandler,
                                 IntcPtr);
    Xil_ExceptionEnable();
    return XST_SUCCESS;
}

static int ParseNextUInt(const char **p, u32 *out) {
    u32 val = 0;
    int has_digit = 0;
    while (**p == ' ' || **p == '\t') (*p)++;
    while (**p >= '0' && **p <= '9') {
        has_digit = 1;
        val = val * 10U + (u32)(**p - '0');
        (*p)++;
    }
    if (!has_digit) return 0;
    *out = val;
    return 1;
}

static void PrintHelp(void) {
    xil_printf("\r\n=== RTC_IP REAL-TIME CLOCK (ARTY A7-35T) ===\r\n");
    xil_printf("Lenh UART (ket thuc bang Enter):\r\n");
    xil_printf("  t HH MM SS       : Dat gio (VD: t 23 59 50)\r\n");
    xil_printf("  d DD MM YYYY     : Dat ngay (VD: d 24 12 2026)\r\n");
    xil_printf("  p                : Tam dung / Tiep tuc (Pause/Run)\r\n");
    xil_printf("  f                : Bat/Tat che do chay nhanh 10Hz de test ngay/thang\r\n");
    xil_printf("  h                : Xem lai huong dan\r\n\r\n");
}

static void HandleCommand(const char *cmd, int *fast_mode) {
    const char *p = cmd;
    RtcDateTime dt;
    u32 a, b, c;

    while (*p == ' ' || *p == '\t') p++;
    if (*p == '\0') return;

    if (*p == 't' || *p == 'T') {
        p++;
        if (ParseNextUInt(&p, &a) && ParseNextUInt(&p, &b) && ParseNextUInt(&p, &c) &&
            a <= 23U && b <= 59U && c <= 59U) {
            RTC_ReadTimeDate(&dt);
            dt.hour = a; dt.min = b; dt.sec = c;
            RTC_LoadTimeDate(&dt);
            xil_printf("-> Da dat gio: %02d:%02d:%02d\r\n", a, b, c);
        } else {
            xil_printf("-> Sai cu phap! Dung: t HH MM SS\r\n");
        }
    } else if (*p == 'd' || *p == 'D') {
        p++;
        if (ParseNextUInt(&p, &a) && ParseNextUInt(&p, &b) && ParseNextUInt(&p, &c) &&
            a >= 1U && a <= 31U && b >= 1U && b <= 12U && c <= 4095U) {
            RTC_ReadTimeDate(&dt);
            dt.day = a; dt.month = b; dt.year = c;
            RTC_LoadTimeDate(&dt);
            xil_printf("-> Da dat ngay: %02d/%02d/%04d\r\n", a, b, c);
        } else {
            xil_printf("-> Sai cu phap! Dung: d DD MM YYYY\r\n");
        }
    } else if (*p == 'p' || *p == 'P') {
        g_ctrl_shadow ^= RTC_CTRL_EN;
        Xil_Out32(RTC_BASEADDR + RTC_REG_CTRL, g_ctrl_shadow);
        xil_printf("-> Trang thai RTC: %s\r\n", (g_ctrl_shadow & RTC_CTRL_EN) ? "RUNNING" : "PAUSED");
    } else if (*p == 'f' || *p == 'F') {
        *fast_mode = !(*fast_mode);
        Xil_Out32(RTC_BASEADDR + RTC_REG_DIVISOR,
                  *fast_mode ? (CLK_FREQ_HZ / 10U - 1U) : (CLK_FREQ_HZ - 1U));
        xil_printf("-> Che do: %s\r\n", *fast_mode ? "NHANH (10 tick/s)" : "CHUAN (1 tick/s)");
    } else if (*p == 'h' || *p == 'H') {
        PrintHelp();
    } else {
        xil_printf("-> Lenh khong hop le (go 'h' de xem tro giup)\r\n");
    }
}

int main(void) {
    char cmd_buf[48];
    u32  cmd_len = 0;
    int  fast_mode = 0;
    RtcDateTime dt = {12, 0, 0, 24, 12, 2026};

    PrintHelp();

    Xil_Out32(RTC_BASEADDR + RTC_REG_CTRL, 0U);
    RTC_ClearIrq();
    Xil_Out32(RTC_BASEADDR + RTC_REG_DIVISOR, CLK_FREQ_HZ - 1U);
    RTC_LoadTimeDate(&dt);

    if (InitInterruptSystem(&InterruptController) != XST_SUCCESS) {
        xil_printf("Loi khoi tao he thong ngat!\r\n");
        return -1;
    }

    g_ctrl_shadow = RTC_CTRL_EN | RTC_CTRL_IRQ_EN;
    Xil_Out32(RTC_BASEADDR + RTC_REG_CTRL, g_ctrl_shadow);

    while (1) {
        if (g_tick_flag) {
            g_tick_flag = 0;
            RTC_ReadTimeDate(&dt);
            xil_printf("[IRQ #%lu] %02d:%02d:%02d  |  %02d/%02d/%04d\r\n",
                       (unsigned long)g_irq_count,
                       dt.hour, dt.min, dt.sec,
                       dt.day, dt.month, dt.year);
        }

        if (!XUartLite_IsReceiveEmpty(STDIN_BASEADDRESS)) {
            char ch = (char)XUartLite_RecvByte(STDIN_BASEADDRESS);
            if (ch == '\r' || ch == '\n') {
                xil_printf("\r\n");
                cmd_buf[cmd_len] = '\0';
                HandleCommand(cmd_buf, &fast_mode);
                cmd_len = 0;
            } else if ((ch == '\b' || ch == 0x7F) && cmd_len > 0) {
                cmd_len--;
                xil_printf("\b \b");
            } else if (ch >= 32 && ch <= 126 && cmd_len < (sizeof(cmd_buf) - 1U)) {
                cmd_buf[cmd_len++] = ch;
                XUartLite_SendByte(STDOUT_BASEADDRESS, (u8)ch);
            }
        }
    }
    return 0;
}

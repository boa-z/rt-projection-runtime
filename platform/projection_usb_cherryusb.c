/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <rtthread.h>
#include <string.h>
#include "projection_usb_cherryusb.h"
#include "projection_status.h"
#ifdef PROJECTION_RTTHREAD_AA_USB
#include "androidauto_usb_cherryusb.h"
#ifndef LPKG_RT_CARPLAY_LUBANLITE_USB
uint8_t usbh_get_hport_active_config_index(struct usbh_hubport *port)
{
    return androidauto_usb_select_config(port);
}
#endif
#endif

#define APPLE_USB_VENDOR_ID 0x05acU

/* Application callers can supply stack or unaligned buffers. Only this owned,
 * cache-line-padded allocation is exposed to DMA, including the Setup stage.
 * Each transfer owns its semaphore/URB so a failed cancel can retain them. */
struct usb_dma_transfer
{
    struct usbh_urb urb;
    struct usb_endpoint_descriptor endpoint;
    usb_osal_sem_t done;
    USB_MEM_ALIGNX struct usb_setup_packet setup;
    USB_MEM_ALIGNX uint8_t data[];
};

static void transfer_complete(void *arg, int nbytes)
{
    (void)nbytes;
    usb_osal_sem_give((usb_osal_sem_t)arg);
}

/* Optional SDK read-only HCD diagnostics; no dependency when absent. */
extern void usbh_ehci_transfer_snapshot(struct usbh_urb *, int)
    __attribute__((weak));

/* Bulk IN reads are also the iAP2 idle poll (200 ms). A no-data timeout is
 * expected; dumping UART state on each poll perturbs scheduling. Enable only
 * for transport bring-up. Actual submission/completion failures still log. */
#ifndef RTCP_USB_TRACE_IN_TIMEOUTS
#define RTCP_USB_TRACE_IN_TIMEOUTS 0
#endif

static int map_urb_error(int error)
{
    if (error == -USB_ERR_TIMEOUT)
        return PROJECTION_ETIMEDOUT;
    if (error == -USB_ERR_NOTCONN || error == -USB_ERR_SHUTDOWN ||
        error == -USB_ERR_NODEV)
        return PROJECTION_ESTATE;
    return PROJECTION_EIO;
}

/* endpoint == NULL selects EP0. Caller buffers are copied only while this
 * function runs; no HCD ever retains a caller's data or stack Setup packet. */
/* One five-second window, copied/reset with interrupts masked. No UART or
 * allocation while measuring; the demo's low-priority reporter drains it. */
struct usb_probe_metric
{
    uint32_t n, total, max, over100;
};
static struct
{
    struct usb_probe_metric in_wait, in_hold, out_wait, out_hold, ep0_wait, ep0_hold;
    uint32_t errors, shorts, last_ep, last_actual, last_length, last_pid;
    int last_rc;
} s_usb_probe;
static void usb_probe_add(struct usb_probe_metric *m, uint32_t elapsed)
{
    ++m->n;
    m->total += elapsed;
    if (elapsed > m->max)
        m->max = elapsed;
    m->over100 += elapsed >= 100;
}
uint32_t usbh_control_probe_now_ms(void)
{
    return (uint32_t)rt_tick_get_millisecond();
}
void usbh_control_probe_record(struct usbh_hubport *hport, uint8_t request,
                               uint32_t wait_ms, uint32_t hold_ms)
{
    /* Carrier only: MAC/setup/enumeration are a different workload. */
    if (hport->device_desc.idVendor != APPLE_USB_VENDOR_ID || request != 0x45)
        return;
    size_t flags = usb_osal_enter_critical_section();
    usb_probe_add(&s_usb_probe.ep0_wait, wait_ms);
    usb_probe_add(&s_usb_probe.ep0_hold, hold_ms);
    usb_osal_leave_critical_section(flags);
}
static void usb_probe_print(const char *name, const struct usb_probe_metric *m)
{
    rt_kprintf("[usb-lock] %s n=%u avg=%u max=%u ge100=%u ms\n", name, m->n,
               m->n ? m->total / m->n : 0, m->max, m->over100);
}
void rtcp_lubanlite_usb_probe_report(void)
{
    static uint32_t previous;
    uint32_t now = usbh_control_probe_now_ms();
    if ((uint32_t)(now - previous) < 5000)
        return;
    uint32_t dt = now - previous;
    previous = now;
    size_t flags = usb_osal_enter_critical_section();
    __typeof__(s_usb_probe) p = s_usb_probe;
    memset(&s_usb_probe, 0, sizeof(s_usb_probe));
    usb_osal_leave_critical_section(flags);
    if (!p.in_hold.n && !p.out_hold.n && !p.ep0_hold.n && !p.errors)
        return;
    rt_kprintf("[usb-lock] dt=%ums errors=%u shorts=%u\n", dt, p.errors, p.shorts);
    usb_probe_print("in_wait", &p.in_wait);
    usb_probe_print("in_hold", &p.in_hold);
    usb_probe_print("out_wait", &p.out_wait);
    usb_probe_print("out_hold", &p.out_hold);
    usb_probe_print("ep0_wait", &p.ep0_wait);
    usb_probe_print("ep0_hold", &p.ep0_hold);
    if (p.errors || p.shorts)
        rt_kprintf("[usb-lock] last_ep=%02x rc=%d actual/length=%u/%u pid=%u\n",
                   p.last_ep, p.last_rc, p.last_actual, p.last_length, p.last_pid);
}

int projection_usb_transfer(struct usbh_hubport *hport,
                            const struct usb_endpoint_descriptor *endpoint,
                            const struct usb_setup_packet *setup, void *data,
                            size_t length, uint32_t timeout_ms,
                            struct usb_bulk_state *pipe, uint32_t generation, bool wait_for_retirement)
{
    if (!hport || (!endpoint && !setup) || (length && !data))
        return PROJECTION_EINVAL;
    if (length > INT32_MAX ||
        length > SIZE_MAX - sizeof(struct usb_dma_transfer) -
                     (CONFIG_USB_ALIGN_SIZE - 1U))
        return PROJECTION_EINVAL;
    usb_osal_mutex_t mutex = pipe ? pipe->mutex : hport->mutex;
    if (!mutex)
        return PROJECTION_ESTATE;
    uint32_t probe_start = usbh_control_probe_now_ms();
    usb_osal_mutex_take(mutex);
    uint32_t probe_locked = usbh_control_probe_now_ms();
    /* Disconnect first withdraws publication, then drains both pipe locks
     * before CherryUSB may destroy the port. A queued old caller must not
     * dereference a released port after acquiring its persistent pipe lock. */
    if (pipe && pipe->attached && (!pipe->attached(hport) || pipe->generation != generation))
    {
        usb_osal_mutex_give(mutex);
        return PROJECTION_ESTATE;
    }
    size_t padded = (length + CONFIG_USB_ALIGN_SIZE - 1U) &
                    ~(size_t)(CONFIG_USB_ALIGN_SIZE - 1U);
    struct usb_dma_transfer *t = rt_malloc_align(sizeof(*t) + padded,
                                                 CONFIG_USB_ALIGN_SIZE);
    if (!t)
    {
        usb_osal_mutex_give(mutex);
        return PROJECTION_ENOMEM;
    }
    memset(t, 0, sizeof(*t) + padded);
    t->done = usb_osal_sem_create(0U);
    if (!t->done)
    {
        rt_free_align(t);
        usb_osal_mutex_give(mutex);
        return PROJECTION_ENOMEM;
    }
    bool input = endpoint ? (endpoint->bEndpointAddress & USB_REQUEST_DIR_IN) != 0U
                          : (setup->bmRequestType & USB_REQUEST_DIR_IN) != 0U;
    if (length && !input)
        memcpy(t->data, data, length);
    if (endpoint)
    {
        t->endpoint = *endpoint;
        usbh_bulk_urb_fill(&t->urb, hport, &t->endpoint,
                           length ? t->data : NULL, (uint32_t)length, 0U,
                           transfer_complete, t->done);
    }
    else
    {
        t->setup = *setup;
        usbh_control_urb_fill(&t->urb, hport, &t->setup,
                              length ? t->data : NULL, (uint32_t)length, 0U,
                              transfer_complete, t->done);
        t->endpoint = *t->urb.ep;
        t->urb.ep = &t->endpoint;
    }
    /* Serialize read/submit/write of the endpoint toggle. Reject detected
     * generation changes and suppress stale toggle updates after reconnect. */
    size_t flags = usb_osal_enter_critical_section();
    bool current = !pipe || pipe->generation == generation;
    if (pipe)
        t->urb.data_toggle = pipe->data_toggle;
    usb_osal_leave_critical_section(flags);
    int ret = current ? usbh_submit_urb(&t->urb) : -USB_ERR_NOTCONN;
    bool reclaim = true;
    if (ret < 0)
    {
        USB_LOG_WRN("USB submit error ep=%02x raw=%d length=%u\r\n",
                    t->urb.ep->bEndpointAddress, ret, (unsigned)length);
        ret = map_urb_error(ret);
    }
    else
    {
        bool completed = usb_osal_sem_take(t->done, timeout_ms) == 0;
        if (!completed)
        {
            if (!endpoint || !input || RTCP_USB_TRACE_IN_TIMEOUTS)
            {
                USB_LOG_WRN("USB wait timeout ep=%02x length=%u actual=%u pid=%u urb=%d\r\n",
                            t->urb.ep->bEndpointAddress, (unsigned)length,
                            (unsigned)t->urb.actual_length, t->urb.data_toggle,
                            t->urb.errorcode);
                if (usbh_ehci_transfer_snapshot)
                    usbh_ehci_transfer_snapshot(&t->urb, -USB_ERR_TIMEOUT);
            }
            /* The callback may run after the initial wait expires, including
             * while UART diagnostics block. A consumed completion still owns
             * valid bytes and the next DATA PID: deliver it normally. Losing
             * either corrupts the shared mux/TLS stream on the next read. */
            completed = usb_osal_sem_take(t->done, 1U) == 0;
            if (!completed)
            {
                /* On cancellation failure retain URB, callback argument and
                 * DMA storage for a possible late HCD access. */
                reclaim = usbh_kill_urb(&t->urb) == 0;
                /* EHCI can complete and release hcpriv just before kill's
                 * critical section. A failed kill then means "already done"
                 * only when the callback semaphore confirms completion. */
                if (!reclaim && usb_osal_sem_take(t->done, 1U) == 0)
                {
                    completed = true;
                    reclaim = true;
                }
                if (wait_for_retirement)
                {
                    while (!reclaim)
                    {
                        completed = usb_osal_sem_take(t->done, 20U) == 0;
                        reclaim = completed || usbh_kill_urb(&t->urb) == 0;
                    }
                }
                if (!completed)
                    ret = PROJECTION_ETIMEDOUT;
            }
        }
        if (completed)
        {
            if (t->urb.errorcode < 0)
            {
                USB_LOG_WRN("USB completion error ep=%02x urb=%d actual=%u pid=%u\r\n",
                            t->urb.ep->bEndpointAddress, t->urb.errorcode,
                            (unsigned)t->urb.actual_length, t->urb.data_toggle);
                ret = map_urb_error(t->urb.errorcode);
            }
            else
            {
                flags = usb_osal_enter_critical_section();
                if (pipe && pipe->generation == generation)
                    pipe->data_toggle = t->urb.data_toggle;
                usb_osal_leave_critical_section(flags);
                size_t actual = t->urb.actual_length;
                size_t prefix = endpoint ? 0U : sizeof(t->setup);
                if (actual < prefix || actual - prefix > length)
                {
                    ret = PROJECTION_EIO;
                }
                else
                {
                    ret = (int)(actual - prefix);
                    if (input && ret > 0)
                        memcpy(data, t->data, (size_t)ret);
                }
            }
        }
    }
    if (pipe && pipe->generation != generation)
        ret = PROJECTION_ESTATE;
    uint32_t probe_end = usbh_control_probe_now_ms();
    usb_osal_mutex_give(mutex);
    if (endpoint)
    {
        flags = usb_osal_enter_critical_section();
        usb_probe_add(input ? &s_usb_probe.in_wait : &s_usb_probe.out_wait,
                      probe_locked - probe_start);
        usb_probe_add(input ? &s_usb_probe.in_hold : &s_usb_probe.out_hold,
                      probe_end - probe_locked);
        bool short_out = !input && ret >= 0 && (size_t)ret != length;
        s_usb_probe.shorts += short_out;
        if (ret < 0 || short_out)
        {
            /* IN idle timeouts are normal, not a missing OUT packet. */
            if (!input || ret != PROJECTION_ETIMEDOUT)
                ++s_usb_probe.errors;
            if (!input || ret != PROJECTION_ETIMEDOUT)
            {
                s_usb_probe.last_ep = endpoint->bEndpointAddress;
                s_usb_probe.last_actual = t->urb.actual_length;
                s_usb_probe.last_length = (uint32_t)length;
                s_usb_probe.last_pid = t->urb.data_toggle;
                s_usb_probe.last_rc = ret;
            }
        }
        usb_osal_leave_critical_section(flags);
    }
    if (reclaim)
    {
        usb_osal_sem_delete(t->done);
        rt_free_align(t);
    }
    else
    {
        USB_LOG_ERR("USB transfer cancel failed; DMA storage quarantined\r\n");
    }
    return ret;
}

bool projection_usb_read_config(struct usbh_hubport *hport, uint8_t index,
                                uint8_t *buffer, size_t capacity,
                                uint16_t *total_length, bool wait_for_retirement)
{
    struct usb_setup_packet setup = {
        .bmRequestType = USB_REQUEST_DIR_IN | USB_REQUEST_STANDARD | USB_REQUEST_RECIPIENT_DEVICE,
        .bRequest = USB_REQUEST_GET_DESCRIPTOR,
        .wValue = (uint16_t)((USB_DESCRIPTOR_TYPE_CONFIGURATION << 8) | index),
        .wLength = 9U,
    };
    int ret = projection_usb_transfer(hport, NULL, &setup, buffer, setup.wLength,
                                      CONFIG_USBHOST_CONTROL_TRANSFER_TIMEOUT, NULL, 0, wait_for_retirement);
    if (ret < 9)
    {
        return false;
    }
    if (buffer[0] < 9U || buffer[1] != USB_DESCRIPTOR_TYPE_CONFIGURATION)
    {
        return false;
    }
    uint16_t total = (uint16_t)((uint16_t)buffer[2] |
                                ((uint16_t)buffer[3] << 8U));
    if (total < 9U || total > capacity)
    {
        rt_kprintf("[usb-desc] config %u: wTotalLength=%u exceeds the "
                   "%u-byte diagnostic buffer\n",
                   index, total, (unsigned)capacity);
        return false;
    }
    setup.wLength = total;
    ret = projection_usb_transfer(hport, NULL, &setup, buffer, total,
                                  CONFIG_USBHOST_CONTROL_TRANSFER_TIMEOUT, NULL, 0, wait_for_retirement);
    if (ret < (int)total)
    {
        return false;
    }
    *total_length = total;
    return true;
}

#ifdef PROJECTION_RTTHREAD_AA_USB
int projection_usb_control(void *port, uint8_t type, uint8_t request, uint16_t value, uint16_t index,
                           uint8_t *data, uint16_t length, uint32_t timeout)
{
    struct usb_setup_packet setup = { .bmRequestType = type, .bRequest = request, .wValue = value, .wIndex = index, .wLength = length };
    int rc = projection_usb_transfer(port, NULL, &setup, data, length, timeout, NULL, 0, true);
    return rc < 0 ? RTAA_EIO : rc;
}

int projection_usb_bulk(struct usbh_hubport *port, const struct usb_endpoint_descriptor *endpoint,
                        uint8_t *toggle, void *data, size_t length, uint32_t timeout)
{
    struct usb_bulk_state pipe = { .data_toggle = *toggle, .mutex = port->mutex };
    int rc = projection_usb_transfer(port, endpoint, NULL, data, length, timeout, &pipe, 0, true);
    *toggle = pipe.data_toggle;
    if (rc == PROJECTION_ETIMEDOUT)
        return endpoint->bEndpointAddress & 0x80 ? 0 : RTAA_ETIMEOUT;
    return rc < 0 ? RTAA_EIO : rc;
}

uint8_t projection_usb_accessory_config(struct usbh_hubport *port)
{
    if (port->bus->busid >= CONFIG_USBHOST_MAX_BUS)
        return 0;
    static uint8_t descriptors[CONFIG_USBHOST_MAX_BUS][1024];
    uint8_t *buffer = descriptors[port->bus->busid];
    for (unsigned index = 0; index < port->device_desc.bNumConfigurations && index < 8U; ++index)
    {
        uint16_t length;
        rtaa_aoa candidate = { 0 };
        if (projection_usb_read_config(port, index, buffer, sizeof(descriptors[0]), &length, true) &&
            !rtaa_aoa_bind(&candidate, port->device_desc.idVendor, port->device_desc.idProduct, buffer, length, 0))
            return index;
    }
    return 0;
}
#endif

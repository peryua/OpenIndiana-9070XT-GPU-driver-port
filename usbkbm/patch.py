#!/usr/bin/env python3
# usbkbm for nkro keyboards like the corsair k60 rgb pro
# their keyboard interface sends a key bitmap the k60 uses report id 1 a modifier
# byte and 152 one bit keys so 21 bytes stock usbkbm only decodes the 6 key
# array and drops these packets so you cant type anything
# this keeps the keyboard in report protocol no SET_PROTOCOL cuz the real k60
# didnt switch and other oses expect report protocol and converts every
# bitmap report into the old 8 byte boot report that usbkbm decodes
# 8 byte boot reports work too array keyboards dont get touched
# usage patch.py usbkbm.c.orig usbkbm.h.orig and it writes usbkbm.c usbkbm.h
import sys

def patch(s, old, new):
    if s.count(old) != 1:
        sys.exit('context not found: ' + old[:70])
    return s.replace(old, new)

c = open(sys.argv[1]).read()
h = open(sys.argv[2]).read()

h = patch(h, '''	hid_vid_pid_t		usbkbm_vid_pid;
''', '''	hid_vid_pid_t		usbkbm_vid_pid;

	/* nkro key bitmap report gets converted to the 8 byte boot report */
	boolean_t		usbkbm_nkro;
	uint8_t			usbkbm_nkro_id;		/* report id 0 means none */
	uint_t			usbkbm_nkro_tlen;	/* report bytes with id */
	uint_t			usbkbm_nkro_mpos;	/* modifier byte after id */
	uint_t			usbkbm_nkro_bpos;	/* first byte of the bitmap */
	uint_t			usbkbm_nkro_bmin;	/* usage of bitmap bit 0 */
	uint_t			usbkbm_nkro_bcnt;	/* bitmap bits */
	uchar_t			usbkbm_nkro_buf[USB_KBD_BOOT_PROTOCOL_PACKET_SIZE];
''')

c = patch(c, '''static int	usbkbm_get_input_format(usbkbm_state_t *);
''', '''static int	usbkbm_get_input_format(usbkbm_state_t *);
static uchar_t	*usbkbm_nkro_to_boot(usbkbm_state_t *, uchar_t *, size_t);
''')

# --- find the bitmap while walking the report items ---
c = patch(c, '''	uint_t i, kbd_page = 0, kpos = 0, klen = 0, limit = 0;
''', '''	uint_t i, kbd_page = 0, kpos = 0, klen = 0, limit = 0;
	int mpos = -1, bpos = -1;
	uint_t bmin = 0, bcnt = 0;
''')
c = patch(c, '''		case HID_KEYBOARD_KEYPAD_KEYS:
			if (!kbd_page) {
				kpos = limit;
				kbd_page = 1;
			}
			klen += rptcnt * rptsz;
''', '''		case HID_KEYBOARD_KEYPAD_KEYS:
			if (!kbd_page) {
				kpos = limit;
				kbd_page = 1;
			}
			klen += rptcnt * rptsz;
			/* one bit per key the 8 modifiers or a key bitmap */
			if (rptsz == 1 && limit % 8 == 0) {
				if (rptcnt == 8 &&
				    kb_rpt->usage_descr[i].usage_min == 0xe0)
					mpos = limit / 8;
				else if (rptcnt > 8 && bpos < 0) {
					bpos = limit / 8;
					bmin = kb_rpt->usage_descr[i].usage_min;
					bcnt = rptcnt;
				}
			}
''')
c = patch(c, '''	kmem_free(kb_rpt, sizeof (hidparser_rpt_t));

	/* Invalid input report format */''', '''	kmem_free(kb_rpt, sizeof (hidparser_rpt_t));

	/*
	 * nkro bitmap keep the boot format for decoding and convert every
	 * report into it with usbkbm_nkro_to_boot
	 */
	if (kbd_page && bpos >= 0 && mpos >= 0 && limit % 8 == 0) {
		usbkbmd->usbkbm_nkro = B_TRUE;
		usbkbmd->usbkbm_nkro_id = (uint8_t)rptid;
		usbkbmd->usbkbm_nkro_tlen = limit / 8 +
		    (rptid != HID_REPORT_ID_UNDEFINED ? 1 : 0);
		usbkbmd->usbkbm_nkro_mpos = mpos;
		usbkbmd->usbkbm_nkro_bpos = bpos;
		usbkbmd->usbkbm_nkro_bmin = bmin;
		usbkbmd->usbkbm_nkro_bcnt = bcnt;
		USB_DPRINTF_L1(PRINT_MASK_OPEN, usbkbm_log_handle,
		    "NKRO keyboard: report %d, %u bytes, %u key bits",
		    rptid, usbkbmd->usbkbm_nkro_tlen, bcnt);
		return (USB_SUCCESS);
	}

	/* Invalid input report format */''')

# --- interrupt path ---
c = patch(c, '''		/*
		 * A data message, consisting of bytes from the keyboard.
		 * Ram them through the translator, only if there are
		 * correct no. of bytes.
		 */
		if (MBLKL(mp) == usbkbmd->usbkbm_report_format.tlen) {''', '''		/* nkro bitmap report or an 8 byte boot report */
		if (usbkbmd->usbkbm_nkro) {
			uchar_t *boot = usbkbm_nkro_to_boot(usbkbmd,
			    mp->b_rptr, MBLKL(mp));

			if (boot != NULL)
				usbkbm_unpack_usb_packet(usbkbmd,
				    usbkbm_streams_callback, boot);
			freemsg(mp);
			continue;
		}

		/*
		 * A data message, consisting of bytes from the keyboard.
		 * Ram them through the translator, only if there are
		 * correct no. of bytes.
		 */
		if (MBLKL(mp) == usbkbmd->usbkbm_report_format.tlen) {''')

# --- polled path for kmdb and panic prompts ---
c = patch(c, '''	/*
	 * If we don't get a valid input report then indicate that,
	 * and we are done.
	 */
	if (size != usbkbmd->usbkbm_report_format.tlen) {
		return (B_FALSE);
	}
''', '''	if (usbkbmd->usbkbm_nkro) {
		uchar_t *boot = usbkbm_nkro_to_boot(usbkbmd, buffer, size);

		if (boot == NULL)
			return (B_FALSE);
		buffer = boot;
		size = USB_KBD_BOOT_PROTOCOL_PACKET_SIZE;
		goto unpack;
	}

	/*
	 * If we don't get a valid input report then indicate that,
	 * and we are done.
	 */
	if (size != usbkbmd->usbkbm_report_format.tlen) {
		return (B_FALSE);
	}
''')
c = patch(c, '''			/* We skip the report id prefix */
			buffer++;
		}
	}
	usbkbm_unpack_usb_packet(usbkbmd, usbkbm_poll_callback, buffer);
''', '''			/* We skip the report id prefix */
			buffer++;
		}
	}
unpack:
	usbkbm_unpack_usb_packet(usbkbmd, usbkbm_poll_callback, buffer);
''')

c = patch(c, '''/*
 * usbkbm_get_input_format() :''', '''/*
 * usbkbm_nkro_to_boot() :
 *	turn one nkro bitmap report into an 8 byte boot report modifiers
 *	reserved and up to six keys more keys means ErrorRollOver like the boot
 *	protocol does 8 byte reports already are boot reports returns
 *	NULL for anything else like other report ids or short packets
 */
static uchar_t *
usbkbm_nkro_to_boot(usbkbm_state_t *usbkbmd, uchar_t *in, size_t len)
{
	uchar_t *out = usbkbmd->usbkbm_nkro_buf;
	uchar_t *p = in;
	uint_t i, n = 0;

	if (len == USB_KBD_BOOT_PROTOCOL_PACKET_SIZE &&
	    len != usbkbmd->usbkbm_nkro_tlen)
		return (in);
	if (len != usbkbmd->usbkbm_nkro_tlen)
		return (NULL);
	if (usbkbmd->usbkbm_nkro_id != HID_REPORT_ID_UNDEFINED) {
		if (*p != usbkbmd->usbkbm_nkro_id)
			return (NULL);
		p++;
	}

	bzero(out, USB_KBD_BOOT_PROTOCOL_PACKET_SIZE);
	out[0] = p[usbkbmd->usbkbm_nkro_mpos];
	for (i = 0; i < usbkbmd->usbkbm_nkro_bcnt; i++) {
		uint_t code = usbkbmd->usbkbm_nkro_bmin + i;

		if (!(p[usbkbmd->usbkbm_nkro_bpos + i / 8] & (1 << (i % 8))))
			continue;
		if (code < 4 || code > 0xff)	/* no event or error usages */
			continue;
		if (n == 6) {
			(void) memset(&out[2], 1, 6);	/* ErrorRollOver */
			break;
		}
		out[2 + n++] = (uchar_t)code;
	}
	return (out);
}

/*
 * usbkbm_get_input_format() :''')

open('usbkbm.c', 'w').write(c)
open('usbkbm.h', 'w').write(h)
print('usbkbm patched')

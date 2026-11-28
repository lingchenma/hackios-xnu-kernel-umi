/* UMI's PM8150B Gen4 fuel gauge and SMB5 charger. Register layouts and
 * units: Xiaomi's umi-q-oss drivers/power/supply/qcom/{fg-reg.h,fg-util.c,
 * smb5-reg.h,smb5-lib.c}. */
#include <pexpert/device_tree.h>

enum {
	UMI_FG_SOC,
	UMI_FG_INFO,
	UMI_SMB_CHARGER,
	UMI_SMB_USB,
	UMI_SMB_DCDC,
	UMI_SMB_TYPEC,
	UMI_SMB_MISC,
	UMI_SMB_BATIF,
	UMI_FG_RRADC,
	UMI_FG_BLOCKS
};
static const uint16_t umi_fg_ppid[] = { 0x240, 0x241, 0x210, 0x213, 0x211, 0x215, 0x216, 0x212, 0x242 };
static uint16_t umi_fg_apid[UMI_FG_BLOCKS];
static uint8_t umi_fg_owner[UMI_FG_BLOCKS];
static vm_offset_t umi_fg_write_ch[UMI_FG_BLOCKS];
static vm_offset_t umi_fg_observer, umi_fg_core;
static bool umi_fg_ready, umi_fg_published;

static uint32_t
umi_fg_word(vm_offset_t address)
{
	uint32_t value = *(volatile uint32_t *)address;
	__asm__ volatile("dmb oshld" ::: "memory");
	return value;
}

static bool
umi_fg_read(unsigned block, uint8_t reg, unsigned bytes, uint32_t *value)
{
	if (block >= UMI_FG_BLOCKS || bytes < 1 || bytes > 4 || umi_fg_apid[block] == 0xffff) return false;
	vm_offset_t window = umi_fg_observer + 0x80u * umi_fg_apid[block];
	uint32_t status;
	uint64_t deadline;

	hakios_spmi_lock();
	clock_interval_to_deadline(2, NSEC_PER_MSEC, &deadline);
	*(volatile uint32_t *)window = (1u << 27) | ((uint32_t)reg << 4) | (bytes - 1);
	__asm__ volatile("dsb osh" ::: "memory");
	do {
		status = umi_fg_word(window + 8);
		if (status & 1) break;
	} while (mach_absolute_time() < deadline);
	bool ok = (status & 15u) == 1;
	if (ok) {
		uint32_t data = umi_fg_word(window + 0x18);
		*value = bytes == 4 ? data : data & ((1u << (8 * bytes)) - 1);
	}
	hakios_spmi_unlock();
	return ok;
}

static bool
umi_fg_write(unsigned block, uint8_t reg, uint8_t value)
{
	if (block >= UMI_FG_BLOCKS || umi_fg_apid[block] == 0xffff ||
	    umi_fg_owner[block] != 0 || !umi_fg_write_ch[block] || !umi_fg_core) return false;
	if (((umi_fg_word(umi_fg_core + 0x900 + 4 * umi_fg_apid[block]) >> 8) & 0xfff) != umi_fg_ppid[block]) {
		return false;
	}
	vm_offset_t channel = umi_fg_write_ch[block];
	uint32_t status = 0;
	uint64_t deadline;

	for (unsigned tries = 0; tries < 3; tries++) {
		hakios_spmi_lock();
		clock_interval_to_deadline(2, NSEC_PER_MSEC, &deadline);
		*(volatile uint32_t *)(channel + 0x10) = value;
		__asm__ volatile("dsb osh" ::: "memory");
		*(volatile uint32_t *)channel = ((uint32_t)reg << 4);
		__asm__ volatile("dsb osh" ::: "memory");
		do {
			status = umi_fg_word(channel + 8);
			if (status & 1) break;
		} while (mach_absolute_time() < deadline);
		hakios_spmi_unlock();
		if ((status & 15u) == 1) return true;
		if (!(status & 8u)) break; /* only retry if dropped */
	}
	printf("UMI SMB5: write block=%u reg=%#x val=%#x failed status=%#x\n",
	    block, reg, value, status);
	return false;
}

static void
umi_smb5_select_target(uint32_t typec_snk, uint32_t apsd_type, uint32_t *target_ma, int32_t *usb_type)
{
	/* Match Xiaomi umi smb5-lib.c: Type-C Rp 3.0A / 1.5A takes precedence over BC1.2 SDP. */
	if (typec_snk & 0x02u) { /* SNK_RP_3P0_BIT */
		*target_ma = 3000;
		*usb_type = 5;
		return;
	}
	if (typec_snk & 0x04u) { /* SNK_RP_1P5_BIT */
		*target_ma = 1500;
		*usb_type = 5;
		return;
	}
	if (apsd_type & (0x40u | 0x20u)) { /* QC_3P0_BIT | QC_2P0_BIT */
		*target_ma = 2000;
		*usb_type = 2;
	} else if (apsd_type & (0x08u | 0x02u)) { /* DCP_CHARGER_BIT | OCP_CHARGER_BIT */
		*target_ma = 1600;
		*usb_type = 2;
	} else if (apsd_type & 0x04u) { /* CDP_CHARGER_BIT */
		*target_ma = 1500;
		*usb_type = 3;
	} else if (apsd_type & 0x10u) { /* FLOAT_CHARGER_BIT */
		*target_ma = 1000;
		*usb_type = 2;
	} else { /* SDP or unknown: preserve USB 2.0 500 mA limit */
		*target_ma = 500;
		*usb_type = (apsd_type & 0x01u) ? 1 : 0;
	}
}

static void umi_smb5_update_icl(uint32_t usb_rt, uint32_t typec_snk, uint32_t apsd_type,
    uint32_t aicl_status, uint32_t settled_ma)
{
	static uint32_t last_applied_ma, rerun_cooldown, rerun_attempts;
	if (!(usb_rt & (1u << 4))) {
		last_applied_ma = 0;
		rerun_cooldown = 0;
		rerun_attempts = 0;
		return;
	}
	if (rerun_cooldown > 0) rerun_cooldown--;
	if (settled_ma > 500) {
		rerun_attempts = 0;
	}

	uint32_t target_ma = 500;
	int32_t usb_type = 0;
	umi_smb5_select_target(typec_snk, apsd_type, &target_ma, &usb_type);
	if (umi_fg_owner[UMI_SMB_USB] != 0) return;
	if (target_ma <= 500) {
		if (last_applied_ma > 500) {
			uint32_t cur_icl = 0;
			if (umi_fg_read(UMI_SMB_USB, 0x70, 1, &cur_icl) && cur_icl > 10) {
				if (umi_fg_write(UMI_SMB_USB, 0x70, 10)) {
					if (umi_fg_owner[UMI_SMB_MISC] == 0) {
						(void)umi_fg_write(UMI_SMB_MISC, 0x44, 0x01u);
					}
					printf("UMI SMB5: restored ICL limit to 500 mA (typec_snk=%#x apsd_type=%#x)\n",
					    typec_snk, apsd_type);
				}
			}
			last_applied_ma = 500;
		}
		return;
	}

	uint32_t cur_icl = 0, usb_opts = 0, icl_ovr = 0, load_cfg = 0, suspend = 0, aicl_opt = 0;
	if (!umi_fg_read(UMI_SMB_USB, 0x70, 1, &cur_icl) ||
	    !umi_fg_read(UMI_SMB_USB, 0x66, 1, &usb_opts) ||
	    !umi_fg_read(UMI_SMB_USB, 0x42, 1, &icl_ovr) ||
	    !umi_fg_read(UMI_SMB_USB, 0x65, 1, &load_cfg) ||
	    !umi_fg_read(UMI_SMB_USB, 0x40, 1, &suspend) ||
	    !umi_fg_read(UMI_SMB_USB, 0x80, 1, &aicl_opt)) return;

	uint8_t want_icl = (uint8_t)(target_ma / 50);
	bool need_update = (cur_icl != want_icl) || !(usb_opts & 0x01u) ||
	    (icl_ovr & 0x01u) || !(load_cfg & 0x10u) || (suspend & 0x01u) || !(aicl_opt & 0x04u);
	/* Re-attaching USB during native handoff can collapse hardware ICL to 500 mA
	 * with aicl=0 even while USBIN_CURRENT_LIMIT_CFG (0x70) stays at 3000 mA. */
	bool collapsed_aicl = !need_update && settled_ma <= 500 && !(aicl_status & 0x01u) &&
	    rerun_cooldown == 0 && rerun_attempts < 3;
	if (!need_update && !collapsed_aicl) return;

	/* Configure SW_OVERRIDE_HC_MODE as in smblib_set_icl_current / smblib_icl_override. */
	bool ok = true;
	if (cur_icl != want_icl) ok &= umi_fg_write(UMI_SMB_USB, 0x70, want_icl);
	if (!(usb_opts & 0x01u)) ok &= umi_fg_write(UMI_SMB_USB, 0x66, (uint8_t)(usb_opts | 0x01u));
	if (icl_ovr & 0x01u) ok &= umi_fg_write(UMI_SMB_USB, 0x42, (uint8_t)(icl_ovr & ~0x01u));
	if (!(load_cfg & 0x10u)) ok &= umi_fg_write(UMI_SMB_USB, 0x65, (uint8_t)(load_cfg | 0x10u));
	if (!(aicl_opt & 0x04u)) ok &= umi_fg_write(UMI_SMB_USB, 0x80, (uint8_t)(aicl_opt | 0x04u));
	if (suspend & 0x01u) ok &= umi_fg_write(UMI_SMB_USB, 0x40, (uint8_t)(suspend & ~0x01u));
	if (umi_fg_owner[UMI_SMB_MISC] == 0) {
		(void)umi_fg_write(UMI_SMB_MISC, 0x44, 0x01u); /* RERUN_AICL_BIT */
	}
	if (collapsed_aicl) {
		rerun_cooldown = 3;
		rerun_attempts++;
		printf("UMI SMB5: reran AICL after settled=%u mA aicl=%#x (attempt %u)\n",
		    settled_ma, aicl_status, rerun_attempts);
	}
	if (ok && last_applied_ma != target_ma) {
		printf("UMI SMB5: raised ICL target to %u mA (typec_snk=%#x apsd_type=%#x)\n",
		    target_ma, typec_snk, apsd_type);
		last_applied_ma = target_ma;
	}
}

/* ICL registers use 50 mA steps. These are policy limits, not measured
 * input current. The direction of the measured battery current is separate. */
static void
umi_smb5_log_input(void)
{
	uint32_t path = 0, phase = 0, apsd = 0, icl = 0, suspend = 0, enable = 0, options = 0, command = 0;
	uint32_t typec_snk = 0, chgr_fcc = 0;
	if (!umi_fg_read(UMI_SMB_DCDC, 0x0a, 2, &path) ||
	    !umi_fg_read(UMI_SMB_CHARGER, 0x06, 2, &phase) ||
	    !umi_fg_read(UMI_SMB_USB, 0x07, 2, &apsd) ||
	    !umi_fg_read(UMI_SMB_DCDC, 0x06, 3, &icl) ||
	    !umi_fg_read(UMI_SMB_USB, 0x40, 1, &suspend) ||
	    !umi_fg_read(UMI_SMB_CHARGER, 0x42, 1, &enable) ||
	    !umi_fg_read(UMI_SMB_USB, 0x66, 1, &options) ||
	    !umi_fg_read(UMI_SMB_USB, 0x70, 1, &command)) return;
	(void)umi_fg_read(UMI_SMB_TYPEC, 0x06, 1, &typec_snk);
	(void)umi_fg_read(UMI_SMB_CHARGER, 0x61, 1, &chgr_fcc);
	printf("UMI SMB5: phase=%u charger_status2=%#x enabled=%u path=%#x aicl=%#x apsd=%#x type=%#x "
	    "typec_snk=%#x suspend=%u ICL(max/status/settled)=%u/%u/%u mA usb_opts=%#x "
	    "configured_icl=%u mA FCC=%u mA\n",
	    phase & 7, phase >> 8, enable & 1, path >> 8, path & 255, apsd & 255, apsd >> 8,
	    typec_snk & 0x0fu, suspend & 1, (icl & 255) * 50, ((icl >> 8) & 255) * 50,
	    (icl >> 16) * 50, options, command * 50, chgr_fcc * 50);
}

static void
umi_fg_init(void)
{
	DTEntry chosen;
	void const *board;
	unsigned int size;
	if (SecureDTLookupEntry(NULL, "/chosen", &chosen) != kSuccess ||
	    SecureDTGetProperty(chosen, "hakios-board", &board, &size) != kSuccess ||
	    size != 4 || memcmp(board, "umi", 4) != 0) return;

	umi_fg_core = ml_io_map(0x0c440000, 0x2000);
	vm_offset_t config = ml_io_map(0x0c40a000, 0x1000);
	umi_fg_observer = ml_io_map(0x0e600000, 0x10000);
	if (!umi_fg_core || !config || !umi_fg_observer) return;
	uint32_t version = umi_fg_word(umi_fg_core), count = umi_fg_word(umi_fg_core + 4) & 0x7ff;
	if (version < 0x50000000 || version >= 0x70000000 || count == 0 || count > 512) return;
	for (unsigned b = 0; b < UMI_FG_BLOCKS; b++) {
		unsigned selected = count;
		uint8_t owner = 0xff;
		for (unsigned ch = 0; ch < count; ch++) {
			uint32_t mapping = umi_fg_word(umi_fg_core + 0x900 + 4 * ch);
			if (((mapping >> 8) & 0xfff) != umi_fg_ppid[b]) continue;
			uint8_t own = (uint8_t)(umi_fg_word(config + 0x700 + 4 * ch) & 7);
			if (selected == count) { selected = ch; owner = own; }
			if (!own) { selected = ch; owner = 0; break; }
		}
		if (selected == count) {
			if (b < UMI_SMB_DCDC) return;
			umi_fg_apid[b] = 0xffff;
			umi_fg_owner[b] = 0xff;
			continue;
		}
		umi_fg_apid[b] = (uint16_t)selected;
		umi_fg_owner[b] = owner;
		if (owner == 0 && (b == UMI_SMB_USB || b == UMI_SMB_MISC || b == UMI_SMB_CHARGER)) {
			umi_fg_write_ch[b] = ml_io_map(0x0c600000UL + 0x10000UL * selected, 0x1000);
		}
	}
	uint32_t soc, info;
	umi_fg_ready = umi_fg_read(UMI_FG_SOC, 0x05, 1, &soc) && soc == 0x10 &&
	    umi_fg_read(UMI_FG_INFO, 0x05, 1, &info) && info == 0x11;
	printf("UMI PM8150B: fuel gauge identified=%d owners(chg=%u usb=%u dcdc=%u typec=%u misc=%u)\n",
	    umi_fg_ready, umi_fg_owner[UMI_SMB_CHARGER], umi_fg_owner[UMI_SMB_USB],
	    umi_fg_owner[UMI_SMB_DCDC], umi_fg_owner[UMI_SMB_TYPEC], umi_fg_owner[UMI_SMB_MISC]);
}

/* Read the monotonic SOC and both V/I shadow copies. Do not publish a mixture
 * of two gauge conversions. Negative IBATT denotes current entering the cell. */
static bool
umi_fg_sample(struct hakios_battery_state *b)
{
	uint32_t soc, vi, copy, phase, usb;
	if (!umi_fg_ready) return false;
	for (unsigned attempt = 0; attempt < 3; attempt++) {
		if (!umi_fg_read(UMI_FG_SOC, 0x09, 2, &soc) ||
		    !umi_fg_read(UMI_FG_INFO, 0xa0, 4, &vi) ||
		    !umi_fg_read(UMI_FG_INFO, 0xa6, 4, &copy)) continue;
		if ((soc & 255) != (soc >> 8) || vi != copy) continue;
		if (!umi_fg_read(UMI_SMB_CHARGER, 0x06, 1, &phase) ||
		    !umi_fg_read(UMI_SMB_USB, 0x10, 1, &usb)) return false;

		uint32_t typec_snk = 0, apsd_type = 0, icl = 0, path = 0;
		(void)umi_fg_read(UMI_SMB_TYPEC, 0x06, 1, &typec_snk);
		(void)umi_fg_read(UMI_SMB_USB, 0x08, 1, &apsd_type);
		(void)umi_fg_read(UMI_SMB_DCDC, 0x0a, 2, &path);
		(void)umi_fg_read(UMI_SMB_DCDC, 0x06, 3, &icl);
		umi_smb5_update_icl(usb, typec_snk & 0x0fu, apsd_type & 0x7fu, path & 0xffu, (icl >> 16) * 50);

		int32_t voltage = (int32_t)((int64_t)(vi & 0xffff) * 122070 / 1000);
		if (voltage < 2500000 || voltage > 5000000) return false;
		uint32_t raw = soc & 255;
		int percent = raw;
		if (raw == 255) percent = 100;
		else if (raw) percent = 1 + ((raw - 1) * 98 + 126) / 253;
		b->percent_hundredths = percent * 100;
		b->voltage_uv = voltage;
		b->current_ua = (int32_t)(-(int64_t)(int16_t)(vi >> 16) * 488281 / 1000);
		b->external = !!(usb & (1u << 4));
		if (b->external) {
			uint32_t target_ma = 500;
			int32_t usb_type = 0;
			umi_smb5_select_target(typec_snk & 0x0fu, apsd_type & 0x7fu, &target_ma, &usb_type);
			b->usb_type = usb_type;
			b->usb_voltage_uv = 5000000;
			if (umi_fg_read(UMI_SMB_DCDC, 0x06, 3, &icl)) {
				uint32_t settled_ma = (icl >> 16) * 50;
				b->usb_current_ua = (int32_t)((settled_ma > 0 ? settled_ma : target_ma) * 1000);
			} else {
				b->usb_current_ua = (int32_t)(target_ma * 1000);
			}
		}
		phase &= 7;
		b->status = 3; /* external supply, no net battery charging */
		if (!b->external) b->status = 2;
		else if (phase >= 1 && phase <= 4 && b->current_ua > 0) b->status = 1;
		else if (phase == 5 && percent == 100) b->status = 4;
		return true;
	}
	return false;
}

// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (C) 2015 SpreadTrum Ltd.
 * SharkL5 VBC v4 DSP startup wire layout from vbc-phy-v4.h.
 */
#ifndef SHARKL5_VBC_ABI_H
#define SHARKL5_VBC_ABI_H
#include <linux/types.h>

/* SND_KCTL_TYPE_MDG */
enum VBC_MDG_ID_E {
	VBC_MDG_DAC0_DSP,
	VBC_MDG_DAC1_DSP,
	VBC_MDG_AP01,
	VBC_MDG_AP23,
	VBC_MDG_MAX
};

struct vbc_mute_dg_para {
	u32 vbc_startup_reload;
	enum VBC_MDG_ID_E mdg_id;
	u32 mdg_mute;
	u32 mdg_step;
};

/* SND_KCTL_TYPE_SRC */
enum SRC_MODE_E {
	SRC_MODE_48000,
	SRC_MODE_44100,
	SRC_MODE_32000,
	SRC_MODE_24000,
	SRC_MODE_22050,
	SRC_MODE_16000,
	SRC_MODE_12000,
	SRC_MODE_11025,
	SRC_MODE_NA,
	SRC_MODE_8000
};

enum VBC_SRC_ID_E {
	VBC_SRC_DAC0,
	VBC_SRC_DAC1,
	VBC_SRC_ADC0,
	VBC_SRC_ADC1,
	VBC_SRC_ADC2,
	VBC_SRC_ADC3,
	VBC_SRC_BT_DAC,
	VBC_SRC_BT_ADC,
	VBC_SRC_FM,
	VBC_SRC_MAX
};

struct vbc_src_para {
	enum VBC_SRC_ID_E src_id;
	int32_t fs;
};

/* SND_KCTL_TYPE_DG */
enum VBC_DG_ID_E {
	VBC_DG_DAC0,
	VBC_DG_DAC1,
	VBC_DG_ADC0,
	VBC_DG_ADC1,
	VBC_DG_ADC2,
	VBC_DG_ADC3,
	VBC_DG_FM,
	VBC_DG_ST,
	/* offload dg is software dg to dsp */
	OFFLOAD_DG,
	VBC_DG_MAX
};

struct vbc_dg_para {
	u32 vbc_startup_reload;
	enum VBC_DG_ID_E dg_id;
	u32 dg_left;
	u32 dg_right;
};

/* SND_KCTL_TYPE_SMTHDG */
enum VBC_SMTHDG_ID_E {
	VBC_SMTHDG_DAC0,
	VBC_SMTHDG_MAX
};

struct vbc_smthdg_para {
	enum VBC_SMTHDG_ID_E smthdg_id;
	u32 smthdg_left;
	u32 smthdg_right;
};

struct vbc_smthdg_step_para {
	enum VBC_SMTHDG_ID_E smthdg_id;
	u32 step;
};

struct vbc_smthdg_module {
	u32 vbc_startup_reload;
	struct vbc_smthdg_para smthdg_dg;
	struct vbc_smthdg_step_para smthdg_step;
};

/* SND_KCTL_TYPE_MIXERDG_MAIN / SND_KCTL_TYPE_MIXERDG_MIX */
enum VBC_MIXERDG_ID_E {
	VBC_MIXERDG_DAC0,
	VBC_MIXERDG_DAC1,
	VBC_MIXERDG_MAX
};

struct vbc_mixerdg_mainpath_para {
	enum VBC_MIXERDG_ID_E mixerdg_id;
	u32 mixerdg_main_left;
	u32 mixerdg_main_right;
};

struct vbc_mixerdg_mixpath_para {
	enum VBC_MIXERDG_ID_E mixerdg_id;
	u32 mixerdg_mix_left;
	u32 mixerdg_mix_right;
};

struct vbc_mixerdg_para {
	u32 vbc_startup_reload;
	enum VBC_MIXERDG_ID_E mixerdg_id;
	struct vbc_mixerdg_mainpath_para main_path;
	struct vbc_mixerdg_mixpath_para mix_path;
};

/* SND_KCTL_TYPE_MIXER */
enum VBC_MIXER_ID_E {
	VBC_MIXER0_DAC0,
	VBC_MIXER1_DAC0,
	VBC_MIXER0_DAC1,
	VBC_MIXER_ST,
	VBC_MIXER_FM,
	VBC_MIXER_MAX
};

enum MIXER_OPS_TYPE {
	NOT_MIX,
	INTERCHANGE,
	HALF_ADD,
	HALF_SUB,
	DATA_INV,
	INTERCHANGE_INV,
	HALF_ADD_INV,
	HALF_SUB_INV,
	MIXER_OPS_TYPE_MAX
};

struct vbc_mixer_para {
	u32 vbc_startup_reload;
	enum VBC_MIXER_ID_E mixer_id;
	enum MIXER_OPS_TYPE type;
};

/* SND_KCTL_TYPE_MUX_ADC_SOURCE */
enum VBC_MUX_ADC_SOURCE_ID_E {
	VBC_MUX_ADC0_SOURCE,
	VBC_MUX_ADC1_SOURCE,
	VBC_MUX_ADC2_SOURCE,
	VBC_MUX_ADC3_SOURCE,
	VBC_MUX_ADC_SOURCE_MAX,
};

enum ADC_SOURCE_VAL {
	ADC_SOURCE_IIS,
	ADC_SOURCE_VBCIF,
	ADC_SOURCE_VAL_MAX,
};

struct vbc_mux_adc_source {
	enum VBC_MUX_ADC_SOURCE_ID_E id;
	enum ADC_SOURCE_VAL val;
};

/* SND_KCTL_TYPE_MUX_DAC_OUT */
enum VBC_MUX_DAC_OUT_ID_E {
	VBC_MUX_DAC0_OUT_SEL,
	VBC_MUX_DAC1_OUT_SEL,
	VBC_MUX_DAC_OUT_MAX,
};

enum VBC_DAC_OUT_MUX_VAL {
	DAC_OUT_FROM_IIS,
	DAC_OUT_FROM_VBCIF,
	DAC_OUT_FORM_MAX,
};

struct vbc_mux_dac_out {
	enum VBC_MUX_DAC_OUT_ID_E id;
	enum VBC_DAC_OUT_MUX_VAL val;
};

/* SND_KCTL_TYPE_MUX_ADC */
enum VBC_MUX_ADCIN_ID_E {
	VBC_MUX_IN_ADC0,
	VBC_MUX_IN_ADC1,
	VBC_MUX_IN_ADC2,
	VBC_MUX_IN_ADC3,
	VBC_MUX_IN_ADC_ID_MAX,
};

enum ADC_IN_VAL {
	ADC_IN_IIS0_ADC,
	ADC_IN_IIS1_ADC,
	ADC_IN_IIS2_ADC,
	ADC_IN_IIS3_ADC,
	ADC_IN_DAC0,
	ADC_IN_DAC1,
	ADC_IN_DAC_LOOP,
	ADC_IN_TDM,
	ADC_IN_MAX,
};

struct vbc_mux_adc_in {
	enum VBC_MUX_ADCIN_ID_E id;
	enum ADC_IN_VAL val;
};

/* SND_KCTL_TYPE_MUX_FM */
enum VBC_MUX_FM_ID_E {
	VBC_FM_MUX,
	VBC_FM_MUX_ID_MAX
};

enum FM_INSEL_VAL {
	FM_IN_FM_SRC_OUT,
	FM_IN_VBC_IF_ADC0,
	FM_IN_VBC_IF_ADC1,
	FM_IN_VBC_IF_ADC2,
	FM_IN_VAL_MAX,
};

struct vbc_mux_fm {
	enum VBC_MUX_FM_ID_E id;
	enum FM_INSEL_VAL val;
};

/* SND_KCTL_TYPE_MUX_ST */
enum VBC_MUX_ST_ID_E {
	VBC_ST_MUX,
	VBC_ST_MUX_ID_MAX
};

enum ST_INSEL_VAL {
	ST_IN_ADC0,
	ST_IN_ADC0_DG,
	ST_IN_ADC1,
	ST_IN_ADC1_DG,
	ST_IN_ADC2,
	ST_IN_ADC2_DG,
	ST_IN_ADC3,
	ST_IN_ADC3_DG,
	ST_IN_VAL_MAX,
};

struct vbc_mux_st {
	enum VBC_MUX_ST_ID_E id;
	enum ST_INSEL_VAL val;
};

/* SND_KCTL_TYPE_MUX_LOOP_DA0 */
enum VBC_MUX_LOOP_DAC0_ID {
	VBC_MUX_LOOP_DAC0,
	VBC_MUX_LOOP_DAC0_MAX,
};

enum LOOP_DAC0_IN_VAL {
	DAC0_SMTHDG_OUT,
	DAC0_MIX1_OUT,
	DAC0_EQ4_OUT,
	DAC0_MBDRC_OUT,
	DAC0_LOOP_OUT_MAX
};

struct vbc_mux_loop_dac0 {
	enum VBC_MUX_LOOP_DAC0_ID id;
	enum LOOP_DAC0_IN_VAL val;
};

/* SND_KCTL_TYPE_MUX_LOOP_DA1 */
enum VBC_MUX_LOOP_DAC1_ID {
	VBC_MUX_LOOP_DAC1,
	VBC_MUX_LOOP_DAC1_MAX,
};

enum LOOP_DAC1_IN_VAL {
	DAC1_MIXER_OUT,
	DAC1_MIXERDG_OUT,
	DA1_LOOP_OUT_MAX,
};

struct vbc_mux_loop_dac1 {
	enum VBC_MUX_LOOP_DAC1_ID id;
	enum LOOP_DAC1_IN_VAL val;
};

/* SND_KCTL_TYPE_MUX_LOOP_DA0_DA1 */
enum VBC_MUX_LOOP_DAC0_DAC1_ID {
	VBC_MUX_LOOP_DAC0_DAC1,
	VBC_MUX_LOOP_DAC0_DAC1_MAX,
};

enum LOOP_DAC0_DAC1_SEL_VAL {
	DAC0_DAC1_SEL_DAC1,
	DAC0_DAC1_SEL_DAC0,
	DAC0_DAC1_SEL_MAX
};

struct vbc_mux_loop_dac0_dac1 {
	enum VBC_MUX_LOOP_DAC0_DAC1_ID id;
	enum LOOP_DAC0_DAC1_SEL_VAL val;
};

/* SND_KCTL_TYPE_MUX_AUDRCD */
enum VBC_MUX_AUDRCD_IN_ID {
	VBC_MUX_AUDRCD01,
	VBC_MUX_AUDRCD23,
	VBC_MUX_AUDRCD_ID_MAX
};

enum VBC_AUDRCD_IN_VAL {
	AUDRCD_IN_ADC0,
	AUDRCD_IN_ADC1,
	AUDRCD_IN_ADC2,
	AUDRCD_IN_ADC3,
	AUDRCD_ADC_IN_MAX,
};

struct vbc_mux_audrcd_in {
	enum VBC_MUX_AUDRCD_IN_ID id;
	enum VBC_AUDRCD_IN_VAL val;
};

/* SND_KCTL_TYPE_MUX_TDM_AUDRCD23 */
enum VBC_MUX_TDM_AUDRCD23_ID {
	VBC_MUX_TDM_AUDRCD23,
	VBC_MUX_TDM_AUDRCD23_MAX,
};

enum VBC_MUX_TDM_AUDRCD23_VAL {
	AUDRCD23_TDM_SEL_AUDRCD23,
	AUDRCD23_TDM_SEL_TDM,
	AUDRCD23_TMD_SEL_MAX,
};

struct vbc_mux_tdm_audrcd23 {
	enum VBC_MUX_TDM_AUDRCD23_ID id;
	enum VBC_MUX_TDM_AUDRCD23_VAL val;
};

/* SND_KCTL_TYPE_MUX_AP01_DSP */
enum VBC_MUX_AP01_DSP_ID_E {
	VBC_MUX_AP01_DSP_PLY,
	VBC_MUX_AP01_DSP_RCD,
	VBC_MUX_AP01_DSP_ID_MAX,
};

enum VBC_MUX_AP01_DSP_VAL {
	AP01_TO_DSP_DISABLE,
	AP01_TO_DSP_ENABLE,
	AP01_TO_DSP_MAX,
};

struct vbc_mux_ap01_dsp {
	enum VBC_MUX_AP01_DSP_ID_E id;
	enum VBC_MUX_AP01_DSP_VAL val;
};

/*
 * SND_KCTL_TYPE_MUX_IIS_TX
 * SND_KCTL_TYPE_MUX_IIS_RX
 */
enum VBC_MUX_IIS_TX_ID_E {
	VBC_MUX_IIS_TX_DAC0,
	VBC_MUX_IIS_TX_DAC1,
	VBC_MUX_IIS_TX_DAC2,
	VBC_MUX_IIS_TX_ID_MAX,
};

enum VBC_MUX_IIS_RX_ID_E {
	VBC_MUX_IIS_RX_ADC0,
	VBC_MUX_IIS_RX_ADC1,
	VBC_MUX_IIS_RX_ADC2,
	VBC_MUX_IIS_RX_ADC3,
	VBC_MUX_IIS_RX_ID_MAX,
};

/* SND_KCTL_TYPE_IIS_PORT_DO */
enum VBC_MUX_IIS_PORT_ID_E {
	VBC_IIS_PORT_IIS0,
	VBC_IIS_PORT_IIS1,
	VBC_IIS_PORT_IIS2,
	VBC_IIS_PORT_IIS3,
	VBC_IIS_PORT_MST_IIS0,
	VBC_IIS_PORT_ID_MAX,
};

enum VBC_IIS_PORT_DO_VAL {
	IIS_DO_VAL_DAC0,
	IIS_DO_VAL_DAC1,
	IIS_DO_VAL_DAC2,
	IIS_DO_VAL_MAX,
};

struct vbc_mux_iis_tx {
	enum VBC_MUX_IIS_TX_ID_E id;
	enum VBC_MUX_IIS_PORT_ID_E val;
};

struct vbc_mux_iis_rx {
	enum VBC_MUX_IIS_RX_ID_E id;
	enum VBC_MUX_IIS_PORT_ID_E val;
};

struct vbc_mux_iis_port_do {
	enum VBC_MUX_IIS_PORT_ID_E id;
	enum VBC_IIS_PORT_DO_VAL val;
};

/* SND_KCTL_TYPE_ADDER */
enum VBC_ADDER_ID_E {
	VBC_ADDER_OFLD,
	VBC_ADDER_FM_DAC0,
	VBC_ADDER_ST_DAC0,
	VBC_ADDER_MAX
};

enum VBC_ADDER_MODE_E {
	ADDER_MOD_IGNORE = 0,
	ADDER_MOD_ADD,
	ADDER_MOD_MINUS,
	ADDER_MOD_MAX,
};

struct vbc_adder_para {
	enum VBC_ADDER_ID_E adder_id;
	enum VBC_ADDER_MODE_E adder_mode_l;
	enum VBC_ADDER_MODE_E adder_mode_r;
};

/* SND_KCTL_TYPE_VOLUME no struct define */

/* SND_KCTL_TYPE_LOOPBACK_TYPE */
enum VBC_LOOPBACK_TYPE_E {
	VBC_LOOPBACK_ADDA,
	/*echo cancellation, noise cancellation etc*/
	VBC_LOOPBACK_AD_ULDL_DA_PROCESS,
	VBC_LOOPBACK_AD_UL_ENCODE_DECODE_DL_DA_PROCESS,
	VBC_LOOPBACK_TYPE_MAX,
};

struct vbc_loopback_para {
	enum VBC_LOOPBACK_TYPE_E loopback_type;
	int voice_fmt;
	int amr_rate;
	int loop_mode;
};

/* SND_KCTL_TYPE_DATAPATH */
enum VBC_DATAPATH_ID_E {
	VBC_DAC0_DP_EN,
	VBC_DAC1_DP_EN,
	VBC_DAC2_DP_EN,
	VBC_ADC0_DP_EN,
	VBC_ADC1_DP_EN,
	VBC_ADC2_DP_EN,
	VBC_ADC3_DP_EN,
	VBC_OFLD_DP_EN,
	VBC_FM_DP_EN,
	VBC_ST_DP_EN,
	VBC_DP_EN_MAX,
};

struct vbc_dp_en_para {
	int id;
	u16 enable;
};

/* SND_KCTL_TYPE_CALL_MUTE */
enum CALL_MUTE_ID {
	VBC_UL_MUTE,
	VBC_DL_MUTE,
	VBC_MUTE_MAX,
};

struct call_mute_para {
	enum CALL_MUTE_ID id;
	u32 mute;
};

/*
 * SND_KCTL_TYPE_IIS_TX_WIDTH_SEL
 * SND_KCTL_TYPE_IIS_TX_LRMOD_SEL
 * SND_KCTL_TYPE_IIS_RX_WIDTH_SEL
 * SND_KCTL_TYPE_IIS_RX_LRMOD_SEL
 */
enum IIS_TX_RX_WD_VAL {
	WD_16BIT,
	WD_24BIT,
	IIS_WD_MAX,
};

enum IIS_TX_RX_LR_MOD_VAL {
	LEFT_HIGH,
	RIGHT_HIGH,
	LR_MOD_MAX,
};

struct vbc_iis_tx_wd_para {
	enum VBC_MUX_IIS_TX_ID_E id;
	enum IIS_TX_RX_WD_VAL value;
};

struct vbc_iis_tx_lr_mod_para {
	enum VBC_MUX_IIS_TX_ID_E id;
	enum IIS_TX_RX_LR_MOD_VAL value;
};

struct vbc_iis_rx_wd_para {
	enum VBC_MUX_IIS_RX_ID_E id;
	enum IIS_TX_RX_WD_VAL value;
};

struct vbc_iis_rx_lr_mod_para {
	enum VBC_MUX_IIS_RX_ID_E id;
	enum IIS_TX_RX_LR_MOD_VAL value;
};

/* SND_KCTL_TYPE_VBC_IIS_MASTER_START */
struct vbc_iis_master_para {
	u32 vbc_startup_reload;
	u32 enable;
};

/* SND_KCTL_TYPE_SBCPARA_SET */
struct sbcenc_param_t {
	int32_t SBCENC_Mode;
	int32_t SBCENC_Blocks;
	int32_t SBCENC_SubBands;
	int32_t SBCENC_SamplingFreq;
	int32_t SBCENC_AllocMethod;
	int32_t SBCENC_min_Bitpool;
	int32_t SBCENC_max_Bitpool;
};

/* SND_KCTL_TYPE_MAIN_MIC_PATH_FROM */
enum VBC_DSP_USED_MAINMIC_TYPE {
	MAINMIC_USED_DSP_NORMAL_ADC,
	MAINMIC_USED_DSP_REF_ADC,
	MAINMIC_USED_MAINMIC_TYPE_MAX,
};

enum VBC_MAINMIC_PATH_VAL {
	MAINMIC_FROM_LEFT,
	MAINMIC_FROM_RIGHT,
	MAINMIC_FROM_MAX,
};

struct mainmic_from_para {
	enum VBC_DSP_USED_MAINMIC_TYPE type;
	enum VBC_MAINMIC_PATH_VAL main_mic_from;
};

/*
 * SND_KCTL_TYPE_EXT_INNER_IIS_MST_SEL
 * selection for vbc iis master from which iis controler.
 */
enum VBC_IIS_MST_SEL_ID {
	IIS_MST_SEL_0,
	IIS_MST_SEL_1,
	IIS_MST_SEL_2,
	IIS_MST_SEL_3,
	IIS_MST_SEL_ID_MAX,
};

enum VBC_MASTER_TYPE_VAL {
	VBC_MASTER_EXTERNAL,
	VBC_MASTER_INTERNAL,
	VBC_MASTER_TYPE_MAX,
};

struct vbc_iis_mst_sel_para {
	enum VBC_IIS_MST_SEL_ID id;
	enum VBC_MASTER_TYPE_VAL mst_type;
};

/* SND_KCTL_TYPE_VOICE_MIX_UL */
struct vbc_voice_pcm_play_t {
	u16 mix_pcm_enable;
	u16 mix_pcm_mode;
};

/**********************************************************************
 * define for SND_VBC_DSP_IO_SHAREMEM_GET / SND_VBC_DSP_IO_SHAREMEM_SET
 **********************************************************************/

/* --------------------defined in audio_sipc.h---------------------------- */

enum{
	VBC_EQ4_DAC0,
	VBC_EQ4_MAX
};

enum{
	VBC_EQ6_DAC0,
	VBC_EQ6_MAX
};

/******************************************************************
 * define for SND_VBC_DSP_FUNC_STARTUP / SND_VBC_DSP_FUNC_SHUTDOWN
 ******************************************************************/
enum {
	VBC_DAI_ID_NORMAL_AP01 = 0,
	VBC_DAI_ID_NORMAL_AP23,
	VBC_DAI_ID_CAPTURE_DSP,
	VBC_DAI_ID_FAST_P,
	VBC_DAI_ID_OFFLOAD,
	VBC_DAI_ID_VOICE,
	VBC_DAI_ID_VOIP,
	VBC_DAI_ID_FM,
	VBC_DAI_ID_LOOP,
	VBC_DAI_ID_PCM_A2DP,
	VBC_DAI_ID_OFFLOAD_A2DP,
	VBC_DAI_ID_BT_CAPTURE_AP,
	VBC_DAI_ID_FM_CAPTURE_AP,
	VBC_DAI_ID_VOICE_CAPTURE,
	VBC_DAI_ID_FM_CAPTURE_DSP,
	VBC_DAI_ID_BT_SCO_CAPTURE_DSP,
	VBC_DAI_ID_FM_DSP,
	VBC_DAI_ID_VOICE_PCM_P,
	VBC_DAI_ID_HFP,
	VBC_DAI_ID_RECOGNISE_CAPTURE,
	VBC_DAI_ID_MAX
};

enum VBC_DA_ID_E {
	VBC_DA0,
	VBC_DA1,
	VBC_DA2,
	VBC_DA_MAX,
};

enum VBC_AD_ID_E {
	VBC_AD0,
	VBC_AD1,
	VBC_AD2,
	VBC_AD3,
	VBC_TDM,
	VBC_AD_MAX,
};

/* bit8 DMIC0_L, bit9 DMIC0_R, bit10 DMIC1_L, bit11 DMIC1_R */
enum VBC_DMIC_SEL_E {
	VBC_DMIC_NONE,
	VBC_DMIC_0L,
	VBC_DMIC_0R,
	VBC_DMIC_0L_0R,
	VBC_DMIC_1L,
	VBC_DMIC_0L_1L,
	VBC_DMIC_0R_1L,
	VBC_DMIC_0L_0R_1L,
	VBC_DMIC_1R,
	VBC_DMIC_0L_1R,
	VBC_DMIC_0R_1R,
	VBC_DMIC_0L_0R_1R,
	VBC_DMIC_1L_1R,
	VBC_DMIC_0L_1L_1R,
	VBC_DMIC_0R_1L_1R,
	VBC_DMIC_0L_0R_1L_1R,
	VBC_DMIC_MAX,
};

struct snd_pcm_stream_info {
	char name[32];
	int id;
	int stream;
};

struct ivsense_smartpa_t {
	int32_t enable;
	int32_t iv_adc_id;
};

#define STARTUP_RESERVED_CNT 8
struct snd_pcm_startup_paras {
	enum VBC_DA_ID_E dac_id;
	enum VBC_AD_ID_E adc_id;
	enum VBC_AD_ID_E ref_adc_id;
	struct vbc_mux_adc_source adc_source[VBC_MUX_ADC_SOURCE_MAX];
	struct vbc_mux_dac_out dac_out[VBC_MUX_DAC_OUT_MAX];
	struct vbc_mux_iis_tx mux_tx[VBC_MUX_IIS_TX_ID_MAX];
	struct vbc_mux_iis_rx mux_rx[VBC_MUX_IIS_RX_ID_MAX];
	struct vbc_mux_iis_port_do iis_do[VBC_IIS_PORT_ID_MAX];
	struct vbc_iis_tx_wd_para tx_wd[VBC_MUX_IIS_TX_ID_MAX];
	struct vbc_iis_tx_lr_mod_para tx_lr_mod[VBC_MUX_IIS_TX_ID_MAX];
	struct vbc_iis_rx_wd_para rx_wd[VBC_MUX_IIS_RX_ID_MAX];
	struct vbc_iis_rx_lr_mod_para rx_lr_mod[VBC_MUX_IIS_RX_ID_MAX];
	struct vbc_loopback_para loopback_para;
	struct vbc_iis_master_para iis_master_para;
	struct vbc_mute_dg_para mdg_para[VBC_MDG_MAX];
	struct vbc_smthdg_module smthdg_modle[VBC_SMTHDG_MAX];
	struct vbc_mixerdg_para mixerdg_para[VBC_MIXERDG_MAX];
	u32 mixerdg_step;
	struct vbc_mixer_para mixer_para[VBC_MIXER_MAX];
	struct sbcenc_param_t sbcenc_para;
	struct ivsense_smartpa_t ivs_smtpa;
	struct vbc_iis_mst_sel_para mst_sel_para[IIS_MST_SEL_ID_MAX];
	u16 voice_record_type;
};

struct sprd_vbc_stream_startup_shutdown {
	struct snd_pcm_stream_info stream_info;
	struct snd_pcm_startup_paras startup_para;
};
#endif

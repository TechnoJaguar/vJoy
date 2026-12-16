/*
 * Compile-time cross-check of vjcore against the real vJoy headers.
 * Build with the vJoy source tree's inc/ folder on the include path
 * (tools/build.ps1 does it). If the stock ABI and ours ever disagree,
 * this file stops compiling.
 */
#include <windows.h>
#include <winioctl.h>
#include <initguid.h>
#include "public.h"                 /* BrunnerInnovation/vJoy inc/public.h */
#include "../core/vjcore.h"
#include <stdio.h>

static_assert(USE_JOYSTICK_API_VERSION == 3, "API version");
static_assert(sizeof(JOYSTICK_POSITION) == sizeof(vj_joystick_position), "JOYSTICK_POSITION size");
static_assert(offsetof(JOYSTICK_POSITION, wAxisX) == offsetof(vj_joystick_position, wAxisX), "wAxisX");
static_assert(offsetof(JOYSTICK_POSITION, wDial) == offsetof(vj_joystick_position, wDial), "wDial");
static_assert(offsetof(JOYSTICK_POSITION, wSteering) == offsetof(vj_joystick_position, wSteering), "wSteering");
static_assert(offsetof(JOYSTICK_POSITION, lButtons) == offsetof(vj_joystick_position, lButtons), "lButtons");
static_assert(offsetof(JOYSTICK_POSITION, bHatsEx3) == offsetof(vj_joystick_position, bHatsEx3), "bHatsEx3");
static_assert(offsetof(JOYSTICK_POSITION, lButtonsEx3) == offsetof(vj_joystick_position, lButtonsEx3), "lButtonsEx3");
static_assert(offsetof(JOYSTICK_POSITION, wAxisVZ) == offsetof(vj_joystick_position, wAxisVZ), "wAxisVZ");

static_assert(LOAD_POSITIONS   == VJ_IOCTL_LOAD_POSITIONS, "LOAD_POSITIONS");
static_assert(GET_POSITIONS    == VJ_IOCTL_GET_POSITIONS, "GET_POSITIONS");
static_assert(GET_FFB_DATA     == VJ_IOCTL_GET_FFB_DATA, "GET_FFB_DATA");
static_assert(GET_FFB_PID_DATA == VJ_IOCTL_GET_FFB_PID_DATA, "GET_FFB_PID_DATA");
static_assert(SET_FFB_PID_DATA == VJ_IOCTL_SET_FFB_PID_DATA, "SET_FFB_PID_DATA");
static_assert(SET_FFB_STAT     == VJ_IOCTL_SET_FFB_STAT, "SET_FFB_STAT");
static_assert(GET_FFB_STAT     == VJ_IOCTL_GET_FFB_STAT, "GET_FFB_STAT");
static_assert(GET_DEV_INFO     == VJ_IOCTL_GET_DEV_INFO, "GET_DEV_INFO");
static_assert(IS_DRV_FFB_CAP   == VJ_IOCTL_IS_DRV_FFB_CAP, "IS_DRV_FFB_CAP");
static_assert(IS_DRV_FFB_EN    == VJ_IOCTL_IS_DRV_FFB_EN, "IS_DRV_FFB_EN");
static_assert(GET_DRV_DEV_MAX  == VJ_IOCTL_GET_DRV_DEV_MAX, "GET_DRV_DEV_MAX");
static_assert(GET_DRV_DEV_EN   == VJ_IOCTL_GET_DRV_DEV_EN, "GET_DRV_DEV_EN");
static_assert(IS_DEV_FFB_START == VJ_IOCTL_IS_DEV_FFB_START, "IS_DEV_FFB_START");
static_assert(GET_DEV_STAT     == VJ_IOCTL_GET_DEV_STAT, "GET_DEV_STAT");
static_assert(GET_DRV_INFO     == VJ_IOCTL_GET_DRV_INFO, "GET_DRV_INFO");
static_assert(RESET_DEV        == VJ_IOCTL_RESET_DEV, "RESET_DEV");

static_assert(VENDOR_N_ID == VJ_VENDOR_ID, "vendor id");
static_assert(PRODUCT_N_ID == VJ_PRODUCT_ID, "product id");
static_assert(VERSION_N == VJ_VERSION_NUMBER, "version number");
static_assert(VJOY_MAX_N_DEVICES == VJ_MAX_DEVICES, "device count");

int main()
{
    printf("ABI matches vJoy %d.%d.%d.%d headers\n", VER_X_, VER_H_, VER_M_, VER_L_);
    return 0;
}

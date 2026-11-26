/*
 * Build time of libmchp-gponoltmac-ploam, -omci, -dba and the kernel driver.
 *
 * The Yocto recipes overwrite this file in do_compile() with the real build
 * time from the build machine's clock. The definition below is only the
 * fallback for manual builds: __DATE__/__TIME__ are pinned to SOURCE_DATE_EPOCH
 * when Yocto builds reproducibly, so they do not show the real build time.
 */
#ifndef MICROCHIP_GPONOLTMAC_BUILDINFO_H
#define MICROCHIP_GPONOLTMAC_BUILDINFO_H
#define MCHP_GPON_BUILD_TIME	__DATE__ " " __TIME__
#endif

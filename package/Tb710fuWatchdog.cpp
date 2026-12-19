/* SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 * Tb710fuWatchdog -- publish the IOWatchdog nub so /usr/libexec/watchdogd
 * can take its "service connected" branch instead of trapping with `brk #1`.
 *
 * Why this file exists
 * --------------------
 * watchdogd's connection body (verified offline with
 * .work/UniXNU/scripts/check-watchdogd-branches.py against
 * sha256 ded4c688e1c2add74acf3e7f9eea5fe2c2c569180ce81492221877944d913a01)
 * is:
 *
 *   IOServiceMatching("IOWatchdog")  @0x10000b454
 *   IOServiceGetMatchingService      @0x10000b448
 *   sysctlbyname("kern.hv_vmm_present") @0x10000bb5c
 *   IOServiceOpen(..., type=1)       @0x10000b460
 *   -> brk #1 at 0x10000ab0c when the service lookup returns 0 and
 *      kern.hv_vmm_present == 0 ("unable to lookup").
 *
 * So the daemon needs exactly one thing from the kernel: an IOService whose
 * C++ metaclass name is "IOWatchdog".  It does not need the SoC watchdog
 * hardware to work.
 *
 * That class is already linked into the kernel we ship: the prelinked
 * com.apple.driver.AppleARMWatchdogTimer kext contributes
 * __ZN10IOWatchdog10gMetaClassE, IOWatchdog::start/newUserClient/
 * checkWatchdog/userspaceCheckin and __ZTV10IOWatchdog (see
 * .work/kernel-44502932009-nm.txt).  What is missing on TB710FU is an
 * *instance*: the kext's personality is
 *
 *   IOProviderClass = AppleARMIODevice
 *   IONameMatch     = wdt,s5l8960x
 *
 * i.e. an Apple-silicon device-tree node that this board's ADT does not have,
 * so AppleARMWatchdogTimer::start() never runs and IOWatchdog::start() (which
 * AppleARMWatchdogTimer::start calls directly at 0xfffffe0008d08a44) never
 * runs either.  `ioreg IOWatchdog` on the device returns shown=0.
 *
 * Why we do not reimplement the driver
 * ------------------------------------
 * AppleARMWatchdogTimer carries ~50 MMIO/SMC methods (_readReg32,
 * _armWatchdogMechanism, _armAONWatchdogTmr, _setSMCWatchdogDeadline,
 * enablePanicLongPeriodWatchdog, ...) and 21 `start.cold.N` assertion paths.
 * SM8650 is not an Apple SoC; there is no register layout to reimplement
 * against.  What we *can* do is start the class that is already there, with
 * all of its userspace-checkin ABI (newUserClient, userspaceCheckin,
 * checkWatchdog, defang refcount) intact.
 *
 * Why we cannot use OSMetaClass::allocClassWithName()
 * ---------------------------------------------------
 * IOWatchdog::MetaClass::alloc() is `mov x0, #0; ret` at
 * 0xfffffe0008d0b6a0 -- the class is abstract-by-allocator, exactly like
 * IOHIDDevice (see package/Tb710fuInput/Tb710fuInputProbe.cpp, which
 * documents the same finding and works around it the same way).  So
 * allocClassWithName("IOWatchdog") returns NULL and we must construct the
 * object ourselves: class operator new, then the C2 constructor with the
 * live metaclass, then adopt the vtable the C2 installs for us.
 *
 * Why we cannot just call IOService::start(provider)
 * --------------------------------------------------
 * IOWatchdog::start(IOService *, uint64_t, uint64_t) is NOT virtual -- it is
 * absent from __ZTV10IOWatchdog and no 8-byte word in __TEXT/__DATA_CONST/
 * __DATA holds a pointer to it (checked over all 383 segments).  It is the
 * only code that allocates fWorkLoop/fCommandGate at [self+144]/[self+160],
 * and IOWatchdog::newUserClient dereferences both.  So the 3-argument start
 * must be called by address.  It ends by calling super::start(provider),
 * which is what publishes the service into the IOService plane.
 *
 * What starting it does (and does not) arm
 * ----------------------------------------
 * With no boot-arg, IOWatchdog::start() sets [self+168]=1 (SoC watchdog),
 * [self+169]=1, [self+172]=1, [self+139]=1 -- but the SoC watchdog *hardware*
 * is only ever armed by AppleARMWatchdogTimer::_armWatchdogMechanism, which
 * does not run here.  The userspace deadline [self+200] is initialised to
 * UINT64_MAX (disarmed) and is only armed to a 90 s deadline by
 * IOWatchdog::userspaceCheckin(), i.e. after watchdogd actually checks in.
 * checkWatchdog() panics only when that deadline expires.
 */

#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <libkern/OSKextLib.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSSymbol.h>
#include <libkern/libkern.h>
#include <mach/kmod.h>
#include <pexpert/pexpert.h>
#include <ptrauth.h>
#include <stdint.h>
#include <string.h>

extern "C" kmod_info_t g_kernel_kmod_info;

namespace {

/* Kernel virtual addresses as they appear in .work/kernel-44502932009-nm.txt.
 * The running kernel is slid; resolve_slide() recovers the delta. */
constexpr uintptr_t kIOWatchdogMetaClassVA = 0xfffffff00cb11900ULL; /* __ZN10IOWatchdog10gMetaClassE */
constexpr uintptr_t kIOWatchdogC2VA        = 0xfffffff008d0b604ULL; /* __ZN10IOWatchdogC2EPK11OSMetaClass */
constexpr uintptr_t kIOWatchdogNewVA       = 0xfffffff008d0b6acULL; /* __ZN10IOWatchdognwEm */
constexpr uintptr_t kIOWatchdogStartVA     = 0xfffffff008d0b6d8ULL; /* __ZN10IOWatchdog5startEP9IOServiceyy */
constexpr uintptr_t kIOWatchdogGlobalVA    = 0xfffffff00cb11928ULL; /* __ZN10IOWatchdog12_gIOWatchdogE */

typedef void (*CtorFn)(void *, const OSMetaClass *);
typedef void *(*NewFn)(size_t);
typedef bool (*StartFn)(void *, IOService *, uint64_t, uint64_t);

uintptr_t gWatchdogSlide;
bool gWatchdogSlideKnown;
const OSMetaClass *gWatchdogMeta;
uint32_t gWatchdogStarted;

const OSMetaClass *find_meta_class(const char *name)
{
	const OSSymbol *symbol = OSSymbol::withCString(name);
	const OSMetaClass *meta = nullptr;

	if (!symbol) {
		return nullptr;
	}
	meta = OSMetaClass::getMetaClassWithName(symbol);
	symbol->release();
	return meta;
}

bool resolve_slide(void)
{
	if (gWatchdogSlideKnown) {
		return gWatchdogMeta != nullptr;
	}
	gWatchdogSlideKnown = true;

	const OSMetaClass *meta = find_meta_class("IOWatchdog");
	if (!meta) {
		/* com.apple.driver.AppleARMWatchdogTimer is prelinked into the kernel
		 * cache, but its personality (wdt,s5l8960x) never matches on SM8650 so
		 * its C++ static constructors (IOWatchdog::gMetaClass) do not run until
		 * we explicitly load the kext by identifier. */
		const OSReturn loadRc =
		    OSKextLoadKextWithIdentifier("com.apple.driver.AppleARMWatchdogTimer");
		meta = find_meta_class("IOWatchdog");
		if (!meta) {
			printf("TB710FU Watchdog: metaclass IOWatchdog not in kernel (kext load=0x%x)\n",
			       (unsigned int)loadRc);
			return false;
		}
	}

	/* Match Tb710fuInputProbe.cpp: on macOS ARM64 the prelinked kernel runs at
	 * 0xfffffe00... which is numerically below the 0xfffffff0... static VA in
	 * kernel-*-nm.txt; unsigned two's-complement wrap-around preserves exact
	 * relative offsets for va + slide. */
	uintptr_t actual = (uintptr_t)meta;
	uintptr_t slide = actual - kIOWatchdogMetaClassVA;
	/* The kernel is mapped with 16 KiB pages; anything else means we matched
	 * a different kernel (or a decoy metaclass) and every offset below would
	 * be wrong. */
	if ((slide & 0x3fffull) != 0) {
		printf("TB710FU Watchdog: implausible kernel slide 0x%lx (actual=0x%lx)\n",
		       (unsigned long)slide, (unsigned long)actual);
		return false;
	}

	gWatchdogSlide = slide;
	gWatchdogMeta = meta;
	return true;
}

template <typename Fn>
Fn rebase(uintptr_t va)
{
	void *address = (void *)(va + gWatchdogSlide);
	return reinterpret_cast<Fn>(ptrauth_sign_unauthenticated(
	    address, ptrauth_key_function_pointer, 0));
}

} /* namespace */

/*
 * Entry point, weak-imported and called from package/Macos27Services.cpp the
 * same way tb710fu_input_start() and tb710fu_cpufreq_start() are.
 */
extern "C" void
tb710fu_watchdog_start(void)
{
	uint32_t expected = 0;
	if (!__atomic_compare_exchange_n(&gWatchdogStarted, &expected, 1u, false,
	                                 __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
		return;
	}

	unsigned int enabled = 1;
	if (PE_parse_boot_argn("tb710fu-watchdog", &enabled, sizeof(enabled)) &&
	    enabled == 0u) {
		printf("TB710FU Watchdog: disabled by tb710fu-watchdog=0\n");
		return;
	}

	if (!resolve_slide()) {
		return;
	}

	/* Already started by someone else?  _gIOWatchdog is set at the end of
	 * IOWatchdog::start(); starting twice would leak a work loop. */
	void *const *global = (void *const *)(kIOWatchdogGlobalVA + gWatchdogSlide);
	if (*global) {
		printf("TB710FU Watchdog: IOWatchdog already running\n");
		return;
	}

	const OSMetaClass *meta = gWatchdogMeta;
	const unsigned int classSize = meta->getClassSize();
	if (classSize < 256u || classSize > 4096u) {
		printf("TB710FU Watchdog: implausible IOWatchdog size %u\n", classSize);
		return;
	}

	OSDictionary *matching = IOService::serviceMatching("IOResources");
	IOService *resources = matching
	    ? IOService::waitForMatchingService(matching, 5000000000ULL)
	    : nullptr;
	if (matching) {
		matching->release();
	}
	if (!resources) {
		printf("TB710FU Watchdog: no IOResources\n");
		return;
	}

	NewFn allocate = rebase<NewFn>(kIOWatchdogNewVA);
	CtorFn construct = rebase<CtorFn>(kIOWatchdogC2VA);
	StartFn start = rebase<StartFn>(kIOWatchdogStartVA);

	void *storage = allocate(classSize);
	if (!storage) {
		printf("TB710FU Watchdog: allocation failed\n");
		resources->release();
		return;
	}

	construct(storage, meta);

	IOService *service = reinterpret_cast<IOService *>(storage);
	if (!service->init()) {
		printf("TB710FU Watchdog: IOWatchdog init failed\n");
		service->release();
		resources->release();
		return;
	}
	if (!service->attach(resources)) {
		printf("TB710FU Watchdog: IOWatchdog attach failed\n");
		service->release();
		resources->release();
		return;
	}

	/* The three-argument overload takes (provider, arg2, arg3); the real
	 * caller passes (provider, 0, flags) and we have no flags to pass. */
	if (!start(storage, resources, 0, 0)) {
		printf("TB710FU Watchdog: IOWatchdog start failed\n");
		service->detach(resources);
		service->release();
		resources->release();
		return;
	}

	service->registerService();
	resources->release();
	printf("TB710FU Watchdog: IOWatchdog published, watchdogd can connect\n");
}

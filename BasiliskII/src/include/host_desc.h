/*
 *  host_desc.h - the computer the emulator runs on, in one line and as a
 *  short name: Gestalt 'SSSi' of both programs, ShapeShiftShaver's profiles
 *  (moved out of sheepshaver_glue.cpp in r80)
 */

#ifndef HOST_DESC_H
#define HOST_DESC_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <string>
#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/utsname.h>
#endif
#if defined(__APPLE__)
#include <sys/sysctl.h>
#elif defined(__HAIKU__)
#include <OS.h>
#endif

// The system and processor the program was made for: "Linux-x86_64"
static inline const char *host_os_arch(void)
{
#if defined(__APPLE__)
#  define HOST_OS "macOS"
#elif defined(_WIN32)
#  define HOST_OS "Windows"
#elif defined(__HAIKU__)
#  define HOST_OS "Haiku"
#else
#  define HOST_OS "Linux"
#endif
#if defined(__aarch64__)
	return HOST_OS "-arm64";
#elif defined(__x86_64__) || defined(_M_X64)
	return HOST_OS "-x86_64";
#else
	return HOST_OS;
#endif
}

// Model, processor's name, system and its version; empty where nothing tells
static inline void host_parts(std::string &model, std::string &cpu, std::string &os)
{
#if defined(__APPLE__)
	char b[256];
	size_t n = sizeof(b);
	if (sysctlbyname("hw.model", b, &n, NULL, 0) == 0) model = std::string(b, strnlen(b, n));
	n = sizeof(b);
	if (sysctlbyname("machdep.cpu.brand_string", b, &n, NULL, 0) == 0) cpu = std::string(b, strnlen(b, n));
	n = sizeof(b);
	if (sysctlbyname("kern.osproductversion", b, &n, NULL, 0) == 0) os = "macOS " + std::string(b, strnlen(b, n));
	int tr = 0;
	n = sizeof(tr);
	if (sysctlbyname("sysctl.proc_translated", &tr, &n, NULL, 0) == 0 && tr)
		os += " (Rosetta)";
#elif defined(__linux__)
	char b[256];
	if (FILE *m = fopen("/sys/devices/virtual/dmi/id/product_name", "r")) {
		if (fgets(b, sizeof(b), m)) model = b;
		fclose(m);
	}
	if (FILE *c = fopen("/proc/cpuinfo", "r")) {
		while (fgets(b, sizeof(b), c))
			if (strncmp(b, "model name", 10) == 0 && strchr(b, ':')) {
				cpu = strchr(b, ':') + 2;
				break;
			}
#if defined(__aarch64__)
			else if (strncmp(b, "CPU part", 8) == 0 && strchr(b, ':')) {	// arm64: a number, no name (the last core's stays)
				const long part = strtol(strchr(b, ':') + 1, NULL, 16);
				cpu = part == 0xd0b ? "Cortex-A76" : part == 0xd08 ? "Cortex-A72" : part == 0xd03 ? "Cortex-A53" :
					  "ARM part " + std::string(strchr(b, ':') + 2);
			}
#endif
		fclose(c);
	}
#if defined(__aarch64__)
	// ARM boards have no DMI table: the device tree has the name ("Raspberry Pi 5 Model B Rev 1.0")
	if (model.empty())
		if (FILE *m = fopen("/proc/device-tree/model", "r")) {
			if (fgets(b, sizeof(b), m)) model = b;
			fclose(m);
		}
#endif
	struct utsname u;
	if (uname(&u) == 0)
		os = std::string("Linux ") + u.release;
#elif defined(_WIN32)
	// r70: the processor's name and the build, from the registry (r68 and r69
	// said "Windows" alone, and the label below became "armwin" on a PC)
	os = "Windows";
	char rb[128]; DWORD rn = sizeof(rb);
	if (RegGetValueA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
					 "ProcessorNameString", RRF_RT_REG_SZ, NULL, rb, &rn) == ERROR_SUCCESS)
		cpu = rb;
	rn = sizeof(rb);
	if (RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
					 "CurrentBuildNumber", RRF_RT_REG_SZ, NULL, rb, &rn) == ERROR_SUCCESS)
		os = std::string(atoi(rb) >= 22000 ? "Windows 11" : "Windows 10") + " build " + rb;
#elif defined(__HAIKU__)
	struct utsname u;
	if (uname(&u) == 0)
		os = std::string("Haiku ") + u.version;
	cpuid_info id;									// the name: 3 x 16 characters
	for (uint32 i = 0x80000002; i <= 0x80000004 && get_cpuid(&id, i, 0) == B_OK; i++)
		for (uint32 r : { id.regs.eax, id.regs.ebx, id.regs.ecx, id.regs.edx })
			cpu.append((const char *)&r, strnlen((const char *)&r, 4));
#endif
	for (std::string *p : { &model, &cpu })
		while (!p->empty() && (p->back() == '\n' || p->back() == ' '))
			p->pop_back();
}

// "macOS 15.7.3, Macmini8,1, Intel(R) Core(TM) i7-8700B CPU @ 3.20GHz"
static inline std::string host_desc(void)
{
	std::string model, cpu, os;
	host_parts(model, cpu, os);
	std::string s = os;
	for (std::string *p : { &model, &cpu })
		if (!p->empty())
			s += (s.empty() ? "" : ", ") + *p;
	return s;
}

// A short name for this machine AND its system, for file names: "mini12tde",
// "mini18seq", "pro13moj", "M4GG", "amdtde" (Alex, 19 Dec: host names repeat
// on cloned Linux disks, and the name must tell the model and the host OS).
// Model: Apple's identifier (the same under macOS and Linux) through a small
// table of years, Apple silicon by its chip, a Raspberry Pi by its number
// ("pi5tde"), other machines by processor
// maker. System: macOS by version, Linux by desktop, Windows "win".
static inline std::string host_machine_label(void)
{
	std::string model, cpu, os, m;
	host_parts(model, cpu, os);
	static const struct { const char *id, *name; } fam[] = {
		{ "Macmini", "mini" }, { "MacPro", "pro" }, { "MacBookAir", "mba" },
		{ "MacBookPro", "mbp" }, { "MacBook", "mb" }, { "iMacPro", "imp" }, { "iMac", "imac" },
	};
	static const struct { const char *id; const char *year; } years[] = {	// identifier's first number
		{ "Macmini3", "09" }, { "Macmini4", "10" }, { "Macmini5", "11" }, { "Macmini6", "12" },
		{ "Macmini7", "14" }, { "Macmini8", "18" },
		{ "MacPro1", "06" }, { "MacPro2", "07" }, { "MacPro3", "08" }, { "MacPro4", "09" },
		{ "MacPro5", "10" }, { "MacPro6", "13" }, { "MacPro7", "19" },
		{ "MacBookAir3", "10" }, { "MacBookAir4", "11" }, { "MacBookAir5", "12" },
		{ "MacBookAir6", "13" }, { "MacBookAir7", "15" }, { "MacBookAir8", "18" }, { "MacBookAir9", "20" },
	};
	const size_t am = cpu.find("Apple M");
	if (am != std::string::npos) {					// Apple silicon: the chip
		m = "M";
		for (size_t i = am + 7; i < cpu.size() && isdigit((unsigned char)cpu[i]); i++)
			m += cpu[i];
		if (cpu.find(" Pro") != std::string::npos) m += "p";
		else if (cpu.find(" Max") != std::string::npos) m += "x";
		else if (cpu.find(" Ultra") != std::string::npos) m += "u";
#if defined(__aarch64__)
	} else if (model.compare(0, 13, "Raspberry Pi ") == 0) {	// "pi5", "pi500", "picm5"
		size_t i = 13;
		m = "pi";
		if (model.compare(i, 15, "Compute Module ") == 0) {
			m += "cm";
			i += 15;
		}
		for (; i < model.size() && isdigit((unsigned char)model[i]); i++)
			m += model[i];
#endif
	} else {
		for (const auto &f : fam)
			if (model.compare(0, strlen(f.id), f.id) == 0) {
				m = f.name;
				const size_t comma = model.find(',');
				const std::string major = model.substr(0, comma);		// "Macmini6"
				const char *y = NULL;
				for (const auto &e : years)
					if (major == e.id)
						y = e.year;
				m += y ? y : major.substr(strlen(f.id)) + "x";			// year, or "mbp11x": the identifier's number
				break;
			}
		if (m.empty())
#if defined(__aarch64__) || defined(_M_ARM64)
			m = "arm";
#else
			m = cpu.find("AMD") != std::string::npos ? "amd" : "pc";	// r70: "arm" only where the program is an ARM one
#endif
	}
	std::string o;
#if defined(__APPLE__)
	const int major = atoi(os.c_str() + (os.compare(0, 6, "macOS ") == 0 ? 6 : 0));
	const char *dot = strchr(os.c_str(), '.');
	const int minor = dot ? atoi(dot + 1) : 0;
	static const struct { int major, minor; const char *name; } mac[] = {
		{ 10, 13, "hsi" }, { 10, 14, "moj" }, { 10, 15, "cat" }, { 11, -1, "bsur" }, { 12, -1, "mon" },
		{ 13, -1, "ven" }, { 14, -1, "son" }, { 15, -1, "seq" }, { 26, -1, "tah" }, { 27, -1, "GG" },
	};
	for (const auto &e : mac)
		if (e.major == major && (e.minor < 0 || e.minor == minor))
			o = e.name;
	if (o.empty())
		o = "os" + std::to_string(major);
#elif defined(_WIN32)
	o = "win";
#else
	const char *d = getenv("XDG_CURRENT_DESKTOP");
	if (getenv("TDEDIR") || getenv("TDE_FULL_SESSION") || (d && (strstr(d, "TDE") || strstr(d, "Trinity"))))
		o = "tde";
	else if (d && *d)
		for (const char *q = d; *q && o.size() < 3; q++) {
			if (isalnum((unsigned char)*q))
				o += (char)tolower((unsigned char)*q);
		}
	else
#ifdef __HAIKU__
		o = "haiku";
#else
		o = "lin";
#endif
#endif
	return m + o;
}

#endif

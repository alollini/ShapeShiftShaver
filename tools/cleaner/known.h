/*
 *  known.h - what serves no purpose in a System Folder, and where
 *
 *  ShapeShiftShaver (C) 2026 Alexandre Lollini (alollini) and contributors
 *  GPL 2 or later (see COPYING)
 *
 *  Two tables made the same night, joined: ShapeShiftShaver's, proved with Mac OS
 *  9.0.4 and 8.1, and Ptolemy-Ports', proved in Classic 9.2.2 (34 files set aside,
 *  all put back). A file is known by its type and creator, which no language
 *  changes, or by the beginning of its name, English or French, small letters
 *  without accents, '|' between them. What is not here is left alone.
 *  Plain C, no Mac header. Texts: MacRoman (\216 is e acute), English then French.
 */

#ifndef KNOWN_H
#define KNOWN_H

enum { SSS = 1, BASILISK = 2, CLASSIC = 4, ALL = 7,
	   CHOICE = 8,								/* shown but not ticked: somebody may use it */
	   EXACT = 16 };							/* the whole name, not its beginning */
enum { CARD, USB, NETCARD, MODEM, DISC, SOUND, PORTABLE, SLEEP, CLOCK, PRINTER, UPDATE, INDEX, SPEECH, PLACES, USERS, TIGER, GL };

static const char *const reasons[][2] = {
	{ "drives a graphics card", "pilote une carte graphique" },
	{ "USB and FireWire: none here", "USB et FireWire : il n'y en a pas ici" },
	{ "drives a real Mac's network port", "pilote la prise r\216seau d'un vrai Mac" },
	{ "modem, infrared: none here", "modem, infrarouge : il n'y en a pas ici" },
	{ "drives a real CD or DVD drive", "pilote un vrai lecteur de CD ou de DVD" },
	{ "drives the sound chip of a real Mac", "pilote la puce de son d'un vrai Mac" },
	{ "for PowerBooks", "pour les PowerBook" },
	{ "puts a real Mac to sleep", "met un vrai Mac en veille" },
	{ "sets the clock: the computer's is used", "r\217gle l'horloge : celle de l'ordinateur sert" },
	{ "shares an old printer plugged into a Mac", "partage une vieille imprimante branch\216e au Mac" },
	{ "asks Apple's servers, gone since", "interroge Apple, qui ne r\216pond plus" },
	{ "indexes the disks for Sherlock: your choice", "indexe les disques pour Sherlock : \210 vous de voir" },
	{ "speech: your choice", "voix : \210 vous de voir" },
	{ "changes of place: your choice", "changements de lieu : \210 vous de voir" },
	{ "several users: your choice", "plusieurs utilisateurs : \210 vous de voir" },
	{ "Tiger does it", "Tiger s'en charge" },
	{ "OpenGL: here it is Tiger's", "OpenGL : ici, c'est celui de Tiger" } };

static const struct {
	short where, why;
	const char *type_creator;					/* 8 letters, ' ' first = any type; 0: by name */
	const char *names;
} known[] = {
	{ ALL, CARD, "    NVDA", 0 }, { ALL, CARD, "shlbtnsl", 0 }, { ALL, CARD, "    ATIM", 0 },
	{ ALL, CARD, 0, "ati |accelerateur 3d|accelerateur graphique|accelerateur video|gestionnaire de ressources ati|gestionnaire mpp ati|"
					"mise a jour gestionnaires ati|openglrendererati|nvidia|3dfx|voodoo|apple qd3d hw|graphics accelerator" },
	{ ALL, USB, "    usbd", 0 }, { ALL, USB, "    dvfw", 0 }, { ALL, USB, "    fw  ", 0 },
	{ ALL, USB, 0, "usb |usbapple|modulemoniteurappleusb|localiseur de logiciels usb|serialshimlib|hid library|enetshimlib|firewire|"
				   "activateur firewire|gestion firewire|quicktime firewire" },
	{ SSS | CLASSIC, NETCARD, 0, "apple enet|airport|apple airport" },	/* (Basilisk II: its network goes through Mac OS's own driver) */
	{ ALL, NETCARD, 0, "tokentalk|token ring|mactcp token|a/rose" },
	{ ALL, MODEM, "    ircp", 0 },
	{ ALL | EXACT, MODEM, 0, "modem|remote access|infrared|infrarouge" },
	{ ALL, MODEM, 0, "modem interne|internal v.90|internal 56k|imac modem|pc card modem|powerbook g3 modem|dialassist|remote only|"
					 "remote seul|opentpt modem|opentpt remote|irda|irlan|irtalk|apple ir |stfinit|stf |global village|geoport|"
					 "express modem|apple telecom" },
	{ ALL, DISC, "INITpsap", 0 }, { ALL, DISC, 0, "apple cd/dvd|gestionnaire cd/dvd|dvd |iomega|gestionnaire iomega" },
	{ SSS | CLASSIC, SOUND, "INITaaud", 0 },
	{ ALL, SLEEP, "    wnkl", 0 }, { ALL, SLEEP, 0, "energy saver|economies d'energie" },
	{ ALL, PORTABLE, 0, "trackpad|powerbook|pc card|password security|autoremounter|button disabler" },
	{ ALL, CLOCK, "appetims", 0 }, { ALL, CLOCK, 0, "time synchronizer|synchronisation d'horloge" },
	{ ALL, PRINTER, "INITpbc2", 0 }, { ALL, PRINTER, 0, "printer share|partage d'imprimantes" },
	{ ALL, UPDATE, 0, "software update|mise a jour de logiciels|horaire mise a jour|moteur mise a jour" },
	{ ALL | CHOICE, INDEX, 0, "fbc index|find by content|indexation automatique|recherche par contenu" },
	{ ALL | CHOICE, SPEECH, 0, "speech|macintalk|speakable" },
	{ ALL | CHOICE, PLACES, 0, "location manager|reglages de mobilite|extension reglages de mobilite" },
	{ ALL | CHOICE, USERS, 0, "multi-user|multiple users|utilisateurs multiples|demarrage multi" },
	{ CLASSIC | EXACT, GL, 0, "openglengine|openglrenderer" },
	{ CLASSIC, TIGER, 0, "appleshare|file sharing|extension partage de fichiers|biblio. partage|partage de fichiers|appletalk|tcp|memory|"
						 "memoire|startup disk|demarrage|monitors|moniteurs|sound manager|gestionnaire audio|mouse|souris" } };

/* A letter of a name, small, without its accent; 0: does not count */
static char plain(unsigned char c)
{
	static const char high[] = "aacenouaaaaaaceeeeiiiinooooouuuu";		/* 80 to 9F */
	static const unsigned char more[] = "\256e\257o\312 \313a\314a\315o\316o\317o\320-\321-\322\"\323\"\324'\325'\330y\331y\345a\346e\347a\350e\351e\352i\353i\354i\355i\356o\357o\361o\362u\363u\364u";
	const unsigned char *p;
	if (c >= 'A' && c <= 'Z')
		return c + 32;
	if (c < 0x80)
		return c;
	if (c < 0xa0)
		return high[c - 0x80];
	for (p = more; *p; p += 2)
		if (*p == c)
			return p[1];
	return 0;
}

/* Does the name (Pascal) begin with one of these? */
static int begins(const unsigned char *name, const char *these, int exact)
{
	const char *p = these;
	while (*p) {
		short i = 1;
		int yes = 1;
		for (; *p && *p != '|'; p++) {
			while (i <= name[0] && !plain(name[i])) i++;
			if (i > name[0] || plain(name[i]) != *p) yes = 0;
			i++;
		}
		while (i <= name[0] && !plain(name[i])) i++;
		if (yes && (!exact || i > name[0]))
			return 1;
		if (*p) p++;
	}
	return 0;
}

/* Of no use here? The rule's number, or -1 */
static int useless(const unsigned char *name, const char *type_creator, int here)
{
	unsigned k;
	for (k = 0; k < sizeof(known) / sizeof(known[0]); k++) {
		const char *t = known[k].type_creator;
		if ((known[k].where & here)
				&& (t ? !memcmp(t + 4, type_creator + 4, 4) && (*t == ' ' || !memcmp(t, type_creator, 4))
					  : begins(name, known[k].names, known[k].where & EXACT)))
			return k;
	}
	return -1;
}

#endif

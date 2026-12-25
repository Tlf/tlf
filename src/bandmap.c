/*
 * Tlf - contest logging program for amateur radio operators
 * Copyright (C) 2011 Thomas Beierlein <tb@forth-ev.de>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301 USA
 */

#include <ctype.h>
#include <pthread.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/time.h>
#include <math.h>
#include <errno.h>

#include "addcall.h"
#include "bandmap.h"
#include "clusterinfo.h"
#include "qtcutil.h"
#include "qtcvars.h"		// Includes globalvars.h
#include "searchcallarray.h"
#include "searchlog.h"
#include "setcontest.h"
#include "tlf_curses.h"
#include "ui_utils.h"
#include "getctydata.h"
#include "dxcc.h"
#include "initial_exchange.h"
#include "bands.h"
#include "lancode.h"
#include "grabspot.h"

#define TOLERANCE 100 		/* spots with a QRG +/-TOLERANCE
				   will be counted as the same QRG */

#define SPOT_COLUMN_WIDTH 22
#define SPOT_FREQ_WIDTH 7
#define SPOT_CALL_WIDTH SPOT_COLUMN_WIDTH-SPOT_FREQ_WIDTH-4     // 3 spaces before and 1 after call

#define DISTANCE(x, y) \
    ( x < y ? y - x : x -y )

#define TOPLINE 14
#define LASTLINE (LINES - 2)

#define LINELENGTH 80
#define COLUMNS ((LINELENGTH - 14) / SPOT_COLUMN_WIDTH)
#define NR_SPOTS ((LASTLINE - TOPLINE + 1) * COLUMNS)

pthread_mutex_t bm_mutex = PTHREAD_MUTEX_INITIALIZER;

/** \brief list sorted by frequency of all recent DX spots
 */
GList *allspots = NULL;

/** \brief sorted list of spots filtered for display
 */
GPtrArray *spots;

bm_config_t bm_config = {
    .allband = true,    /* show all bands */
    .allmode = true,    /* show all mode */
    .showdupes = true,  /* show dupes */
    .skipdupes = true,	/* skip dupes during grab */
    .lifetime = 900,    /* default lifetime */
    .onlymults = false, /* DO NOT show ONLY multipliers */
    .show_out_of_band = false,  /* do not show out-of-band spots */
};

static char *qtc_format(char *call);
static gint cmp_freq(spot *a, spot *b);
void free_spot(spot *data);
static spot *copy_spot(spot *data);

/*
 * write bandmap spots to a file
 */
void bmdata_write_file() {

    FILE *fp;
    spot *sp;
    GList *found;
    struct timeval tv;

    if ((fp = fopen(".bmdata.dat", "w")) == NULL) {
	attron(modify_attr(COLOR_PAIR(CB_DUPE) | A_BOLD));
	mvaddstr(13, 29, "can't open bandmap data file!");
	refreshp();
	return;
    }

    gettimeofday(&tv, NULL);

    pthread_mutex_lock(&bm_mutex);

    found = allspots;
    fprintf(fp, "%d\n", (int)tv.tv_sec);
    while (found != NULL) {
	sp = found->data;
	fprintf(fp, "%s;%d;%d;%d;%c;%u;%d;%d;%d;%s;%d\n",
		sp->call, sp->freq, sp->mode, sp->bandindex,
		sp->node, sp->timeout, sp->dupe, sp->cqzone,
		sp->ctynr, g_strchomp(sp->pfx), sp->mult);
	found = found->next;
    }

    pthread_mutex_unlock(&bm_mutex);

    fclose(fp);
}

/*
 * read bandmap spots from file, put them to allspots list
 */
void bmdata_read_file() {
    FILE *fp;
    struct timeval tv;
    int timediff, last_bm_save_time, fc, read;
    char *line = NULL;
    char *token;
    size_t line_len;
    static bool bmdata_parsed = false;

    if (bmdata_parsed)
	return;

    if ((fp = fopen(".bmdata.dat", "r")) != NULL) {
	bmdata_parsed = true;
	if ((read = getline(&line, &line_len, fp)) != -1) {
	    sscanf(line, "%d", &last_bm_save_time);
	    gettimeofday(&tv, NULL);
	    timediff = (int)tv.tv_sec - last_bm_save_time;
	    if (timediff < 0)
		timediff = 0;

	    while ((read = getline(&line, &line_len, fp)) != -1) {
		if (read > 0) {
		    spot *entry = g_new0(spot, 1);
		    fc = 0;
		    token = strtok(line, ";");
		    while (token != NULL) {
			switch (fc) {
			    case 0:		entry -> call = g_strdup(token);
				break;
			    case 1:		sscanf(token, "%d", &entry->freq);
				break;
			    case 2:		sscanf(token, "%hhd", &entry->mode);
				break;
			    case 3:	        // re-evaluate band index
				entry->bandindex = freq2bandindex(entry->freq);
				break;
			    case 4:		sscanf(token, "%c", &entry->node);
				break;
			    case 5:		sscanf(token, "%u", &entry->timeout);
				break;
			    case 6:     // dupe is transient, not read back
				entry->dupe = false;
				break;
			    case 7:		sscanf(token, "%d", &entry->cqzone);
				break;
			    case 8:		sscanf(token, "%d", &entry->ctynr);
				break;
			    case 9:		entry->pfx = g_strdup(token);
				break;
			    case 10:    // mult is transient, not read back
				entry->mult = false;
				break;
			}
			fc++;
			token = strtok(NULL, ";");
		    }

		    if (entry->timeout > timediff) {
			entry->timeout -= timediff;	/* remaining time */
			allspots = g_list_insert_sorted(allspots, entry, (GCompareFunc)cmp_freq);
		    } else {
			free_spot(entry);
		    }
		}
	    }
	    if (errno == ENOMEM) {
		fprintf(stderr, "Error in: %s:%d", __FILE__, __LINE__);
		perror("RuntimeError: ");
		exit(EXIT_FAILURE);
	    }
	} else {
	    perror("RuntimeError: ");
	    exit(EXIT_FAILURE);
	}

	free(line);

	fclose(fp);
    }
}

/** \brief initialize bandmap
 *
 * initialize colors and data structures for bandmap operation
 */
void bm_init() {
    static bool bm_initialized = false;

    if (bm_initialized)
	return;

    pthread_mutex_lock(&bm_mutex);

    init_pair(CB_NEW, COLOR_CYAN, COLOR_WHITE);
    init_pair(CB_NORMAL, COLOR_BLUE, COLOR_WHITE);
    init_pair(CB_DUPE, COLOR_BLACK, COLOR_WHITE);
    init_pair(CB_OLD, COLOR_YELLOW, COLOR_WHITE);

    spots = g_ptr_array_new_full(128, (GDestroyNotify)free_spot);

    bmdata_read_file();

    pthread_mutex_unlock(&bm_mutex);

    bm_initialized = true;
}

/** \brief guess mode based on frequency
 *
 * \return CWMODE, DIGIMODE or SSBMODE
 */
static int freq2mode(freq_t freq, int band) {
    if (freq <= cwcorner[band])
	return CWMODE;
    else if (freq < ssbcorner[band])
	return DIGIMODE;
    else
	return SSBMODE;
}

/** \brief try to determine mode from spot's comment
 *
 * \return valid mode, or -1 if unknown
 */
static int comment2mode(const char *comment) {

    if (g_str_has_prefix(comment, "CW ")) {

	return CWMODE;

    } else if (g_str_has_prefix(comment, "RTTY ")
	       || g_str_has_prefix(comment, "FT8 ")
	       || g_str_has_prefix(comment, "FT4 ")) {

	return DIGIMODE;

    }

    return -1;  // mode unknown; will be determined from the frequency
}

/** \brief add DX spot message to bandmap
 *
 * check if cluster message is a dx spot,
 * if so split it into pieces and insert in spot list */
void bm_add(const char *s) {
    char *line;
    char *call;
    char node = ' ';

    line = g_strdup(s);
    if (!is_dx_spot(line)) {
	g_free(line);
	return;
    }

    if ((call = strtok(line + 26, " \t")) == NULL) {
	g_free(line);
	return;
    }

    char mode = comment2mode(line + 39);

    if (strncmp(line + 6, "TLF-", 4) == 0)
	node = line[10];		/* get sending node id */

    bandmap_addspot(call, atof(line + 16) * 1000, mode, node);
    g_free(line);
}

/* compare functions to search in list */
static gint	cmp_call(spot *ldata, char *call) {

    return g_strcmp0(ldata->call, call);
}

static gint	cmp_freq(spot *a, spot *b) {
    unsigned int af = a->freq;
    unsigned int bf = b->freq;

    if (af < bf)  return -1;
    if (af > bf)  return  1;
    return 0;
}

/* free an allocated spot */
void free_spot(spot *data) {
    g_free(data->call);
    g_free(data->pfx);
    g_free(data);
}

/** add a new spot to bandmap data
 * \param call  	the call to add
 * \param freq 		on which frequency heard
 * \param mode 		mode from the spot line, -1 if not available
 * \param node		reporting node
 */
void bandmap_addspot(char *call, freq_t freq, char mode, char node) {
    /* - if a spot on that band and mode is already in list replace old entry
     *   with new one and set timeout to SPOT_NEW,
     *   otherwise add it to the list as new
     * - if other call on same frequency (with some TOLERANCE) replace it and set
     *   timeout to SPOT_NEW
     * - all frequencies from cluster are rounded to 100 Hz,
     *   remember all other frequencies exactly
     *   but display only rounded to 100 Hz - sort exact
     */
    GList *found;
    int bandindex;
    dxcc_data *dxccdata;
    int dxccindex;
    int wi;
    char *lastexch;
    struct ie_list *current_ie;

    /* add only HF spots */
    if (freq > 30000000)
	return;

    bandindex = freq2bandindex(freq);
    if (mode < 0) {
	mode = freq2mode(freq, bandindex);
    }

    /* acquire bandmap mutex */
    pthread_mutex_lock(&bm_mutex);

    /* look if call is already on list in that mode and band */
    /* each call is allowed in every combination of band and mode
     * but only once */
    found = g_list_find_custom(allspots, call, (GCompareFunc)cmp_call);

    while (found != NULL) {

	/* if same band and mode -> found spot already in list */
	if (((spot *)found->data)->bandindex == bandindex &&
		((spot *)found->data)->mode == mode)
	    break;

	found = g_list_find_custom(found->next, call, (GCompareFunc)cmp_call);
    }

    /* if already in list on that band and mode
     * 		-> set timeout to SPOT_NEW, and set new freq and reporting node
     *   		if freq has changed enough sort list anew by freq
     */
    if (found) {
	((spot *)found->data)->timeout = SPOT_NEW;
	((spot *)found->data)->node = node;
	if (DISTANCE(((spot *)found->data)->freq, freq) > TOLERANCE) {
	    ((spot *)found->data)->freq = freq;
	    allspots = g_list_sort(allspots, (GCompareFunc)cmp_freq);
	}
    } else {
	/* if not in list already -> prepare new entry and
	 * insert in list at correct freq */
	spot *entry = g_new(spot, 1);
	entry -> call = g_strdup(call);
	entry -> freq = freq;
	entry -> mode = mode;
	entry -> bandindex = bandindex;
	entry -> node = node;
	entry -> timeout = SPOT_NEW;
	entry -> dupe = 0;	/* Dupe will be determined later. */
	entry -> mult = false;	/* Mult will be determined later. */

	lastexch = NULL;
	dxccindex = getctynr(entry->call);
	if (CONTEST_IS(CQWW)) {
	    // check if the callsign exists in worked list
	    wi = lookup_worked(call);
	    if (wi >= 0) {
		lastexch = g_strdup(worked[wi].exchange);
	    }

	    if (lastexch == NULL && main_ie_list != NULL) {
		current_ie = main_ie_list;

		while (current_ie) {
		    if (strcmp(call, current_ie->call) == 0) {
			lastexch = g_strdup(current_ie->exchange);
			break;
		    }
		    current_ie = current_ie->next;
		}
	    }
	}
	if (dxccindex > 0) {
	    dxccdata = dxcc_by_index(dxccindex);
	    entry -> cqzone = dxccdata->cq;
	    if (lastexch != NULL) {
		entry -> cqzone = atoi(lastexch);
		g_free(lastexch);
	    }
	    entry -> ctynr = dxccindex;
	    entry -> pfx = g_strdup(dxccdata->pfx);
	} else {
	    entry -> cqzone = 0;
	    entry -> ctynr = 0;
	    entry -> pfx = g_strdup("");
	}
	allspots = g_list_insert_sorted(allspots, entry, (GCompareFunc)cmp_freq);
	/* lookup where it is */
	found = g_list_find(allspots, entry);
    }

    /* check that spot is unique on freq +/- TOLERANCE Hz,
     * drop other entries if needed */
    if (found->prev &&
	    (DISTANCE(((spot *)(found->prev)->data)->freq, freq) < TOLERANCE)) {
	spot *olddata;
	olddata = found->prev->data;
	allspots = g_list_remove_link(allspots, found->prev);
	free_spot(olddata);
    }
    if (found->next &&
	    (DISTANCE(((spot *)(found->next)->data)->freq, freq) < TOLERANCE)) {
	spot *olddata;
	olddata = found->next->data;
	allspots = g_list_remove_link(allspots, found->next);
	free_spot(olddata);
    }

    pthread_mutex_unlock(&bm_mutex);
}

void bandmap_age() {
    /*
     * go through all entries
     *   + decrement timeout
     *   + if dead -> drop it from collection
     */

    pthread_mutex_lock(&bm_mutex);

    GList *list = allspots;

    while (list) {
	spot *data = list->data;
	GList *temp = list;
	list = list->next;
	if (data->timeout) {
	    data->timeout--;
	}
	if (data->timeout == 0) {
	    allspots = g_list_remove_link(allspots, temp);
	    free_spot(data);
	}
    }

    pthread_mutex_unlock(&bm_mutex);
}

/** check if call is new multi
 *
 * \return true if new multi
 */
bool bm_ismulti(spot *data) {

    if (data == NULL || data->cqzone <= 0 || data->ctynr <= 0) {
	return false;   // no data
    }

    /* countries/continents excluded by EXCLUDE_MULTILIST are never multis */
    if (check_veto(data->ctynr)) {
	return false;
    }

    if (contest->is_multi) {
	return contest->is_multi(data);
    }

    return general_ismulti(data);
}

/** check if call is a dupe
 *
 * \return true if is dupe
 */
/** \todo should check band AND mode if already worked.... */

bool bm_isdupe(char *call, int band) {

    /* spots for warc bands are never dupes */
    if (IsWarcIndex(band))
	return false;

    int found = lookup_worked(call);

    if (found == -1)		/* new call */
	return false;

    if (qtcdirection > 0) {
	struct t_qtc_store_obj *qtc_obj = qtc_get(call);
	if (qtc_obj->total > 0 && qtc_obj->total < 10) {
	    return false;
	}
	if (qtc_obj->total == 0 && qtc_obj->capable > 0) {
	    return false;
	}
    }

    if (worked[found].band & inxes[band]) {
	return worked_in_current_minitest_period(found);
    }

    return false;
}

static void bm_show_info() {

    int curx, cury;

    getyx(stdscr, cury, curx);		/* remember cursor */

    /* show info field on the right */
    attrset(COLOR_PAIR(CB_DUPE) | A_BOLD);
    move(TOPLINE, 66);
    vline(ACS_VLINE, LINES - TOPLINE - 1);

    int middle = (LINES - 1 + TOPLINE) / 2;
    int arrow = (grab_up ? ACS_DARROW : ACS_UARROW);
    mvaddch(middle - 1, 66, arrow);
    mvaddch(middle, 66, arrow);
    mvaddch(middle + 1, 66, arrow);

    mvprintw(LASTLINE - 5, 67, " bands: %s", bm_config.allband ? "all" : "own");
    mvprintw(LASTLINE - 4, 67, " modes: %s", bm_config.allmode ? "all" : "own");
    mvprintw(LASTLINE - 3, 67, " dupes: %s", bm_config.showdupes ? "yes" : "no");
    mvprintw(LASTLINE - 2, 67, " onl.ml: %s", bm_config.onlymults ? "yes" : "no");

    attrset(COLOR_PAIR(CB_NEW) | A_BOLD);
    mvaddstr(LASTLINE - 1, 67, " NEW");

    attrset(COLOR_PAIR(CB_NORMAL));
    printw(" SPOT");

    attrset(COLOR_PAIR(CB_OLD));
    printw(" OLD");

    attrset(COLOR_PAIR(CB_DUPE) | A_BOLD);
    mvaddstr(LASTLINE, 67, " dupe");

    attrset(COLOR_PAIR(CB_NORMAL));
    printw(" M");
    attrset(COLOR_PAIR(CB_DUPE) | A_BOLD);
    printw("-ulti");

    attroff(A_BOLD | A_STANDOUT);

    move(cury, curx);			/* reset cursor */
}

/* helper function for bandmap display
 * mark entries according to age, source and worked state. Mark new multis
 * - new 	bright blue
 * - normal	blue
 * - aged	brown
 * - worked	grey, small caps */
static void colorize_spot(spot *data) {

    if (data -> timeout > SPOT_NORMAL)
	attrset(COLOR_PAIR(CB_NEW) | A_BOLD);

    else if (data -> timeout > SPOT_OLD)
	attrset(COLOR_PAIR(CB_NORMAL));

    else
	attrset(COLOR_PAIR(CB_OLD));

    if (data->dupe && bm_config.showdupes) {
	attrset(COLOR_PAIR(CB_DUPE) | A_BOLD);
	attroff(A_STANDOUT);
    }
}

/*
 * copy string to buffer but truncate it to n characters
 * If truncated show it by replacing last two chars by '..'
 * The buffer has to be at least n+1 chars long.
 */
static void str_truncate(char *buffer, char *string, int n) {
    if (strlen(string) > n) {
	g_strlcpy(buffer, string, n - 1);   	/* truncate to n-2 chars */
	strcat(buffer, "..");
    } else {
	g_strlcpy(buffer, string, n + 1); 	/* copy up to n chars */
    }
}

/*
 * format bandmap call output for WAE
 * - prepare and return a temporary string from call and number of QTCs
 *   (if any)
 */
static char *qtc_format(char *call) {
    char tcall[15];
    char qtcflag;
    struct t_qtc_store_obj *qtc_temp_ptr;

    qtc_temp_ptr = qtc_get(call);
    qtcflag = qtc_get_value(qtc_temp_ptr);

    if (qtc_temp_ptr->total <= 0 && qtcflag == '\0') {
	str_truncate(tcall, call, SPOT_CALL_WIDTH);
    } else {
	str_truncate(tcall, call, SPOT_CALL_WIDTH - 2);
	sprintf(tcall + strlen(tcall), " %c", qtcflag);
    }
    return g_strdup(tcall);
}

/* helper function for bandmap display
 * add QTC flags for WAE contest
 * convert dupes to lower case
 */
static char *format_spot(spot *data) {
    char *temp;
    char *temp2;

    if (qtcdirection > 0) {
	temp = qtc_format(data->call);
    } else
	temp = g_strdup(data->call);

    if (data->dupe && bm_config.showdupes) {
	temp2 = temp;
	temp = g_ascii_strdown(temp2, -1);
	g_free(temp2);
    }
    return temp;
}

static char get_spot_marker(spot *data) {
    if (data->bandindex == BANDINDEX_OOB) {
	return 'X';
    }
    if (data->mult) {
	return 'M';
    }

    return ' ';
}


/* helper function for bandmap display
 * shows formatted spot on actual cursor position
 */
static void show_spot(spot *data) {
    attrset(COLOR_PAIR(CB_DUPE) | A_BOLD);
    printw("%7.1f%c", (data->freq / 1000.),
	   (data->node == thisnode ? '*' : data->node));

    char marker = get_spot_marker(data);
    if (marker != ' ') {
	attrset(COLOR_PAIR(CB_NORMAL));
    }
    addch(marker);
    if (marker != ' ') {
	attrset(COLOR_PAIR(CB_DUPE) | A_BOLD);
    }

    char *temp = format_spot(data);
    colorize_spot(data);
    printw(" %-12s", temp);
    g_free(temp);
}

/* helper function for bandmap display
 * shows spot on actual working frequency
 */
static void show_spot_on_qrg(spot *data) {

    printw("%7.1f%c%c ", (data->freq / 1000.),
	   (data->node == thisnode ? '*' : data->node),
	   get_spot_marker(data));

    char *temp = format_spot(data);
    printw("%-12s", temp);
    g_free(temp);
}

/* helper function for bandmap display
 * advance to display position for next spot
 */
static void next_spot_position(int *y, int *x) {
    *y += 1;
    if (*y == LASTLINE + 1) {
	*y = TOPLINE;
	*x += SPOT_COLUMN_WIDTH;
    }
}

/* helper function for bandmap display
 * provide center frequency for display
 *
 * If we have a rig online, read the frequency from it.
 * Otherwise calculate center frequency from band and mode
 * as middle value of the band/mode corners.
 */
static freq_t bm_get_center(int band, int mode) {
    freq_t centerfrequency;

    if (trx_control)
	return freq;		/* return freq from rig */

    /* calculate center frequency for current band and mode */
    if (CWMODE == mode) {
	centerfrequency = (bandcorner[band][0] + cwcorner[band]) / 2.;
    } else if (SSBMODE == mode) {
	centerfrequency = (ssbcorner[band] + bandcorner[band][1]) / 2.;
    } else {
	centerfrequency = (cwcorner[band] + ssbcorner[band]) / 2.;
    }
    return centerfrequency;
}

/* small helpers for filter_spots() */
static bool band_matches(spot *data) {
    return (data->bandindex == bandinx);
}

static bool mode_matches(spot *data) {
    return (data->mode == trxmode);
}

/*
 * filter 'allspots' list according to settings and prepare 'spots' array with
 * selected spots
 * !! should only be used with bm_mutex locked !!
 */
static void filter_spots() {
    GList *list;
    spot *data;

    if (spots)
	g_ptr_array_free(spots, TRUE);		/* free spot array */
    /* allocate new one */
    spots = g_ptr_array_new_full(128, (GDestroyNotify)free_spot);

    for (list = allspots; list; list = list->next)	{
	data = list->data;

	/* check and mark spot as dupe */
	data->dupe = bm_isdupe(data->call, data->bandindex);

	/* ignore spots on WARC bands if in contest mode */
	if (iscontest && IsWarcIndex(data->bandindex))
	    continue;

	/* ignore dupes if not forced */
	if (data->dupe && !bm_config.showdupes)
	    continue;

	/* Ignore non-multis if we want to show only multis */
	data->mult = bm_ismulti(data);
	if (!data->mult && bm_config.onlymults)
	    continue;

	/* ignore out-of-band spots if configured so */
	if (data->bandindex == BANDINDEX_OOB && !bm_config.show_out_of_band) {
	    continue;
	}

	/* if spot is allband or allmode is set or band or mode matches
	 * than add to the filtered 'spot' array
	 */
	if ((bm_config.allband || band_matches(data)) &&
		(bm_config.allmode || mode_matches(data))) {

	    spot *copy = copy_spot(data);
	    g_ptr_array_add(spots, copy);
	}
    }
}


/* index to first displayed entry from filtered spot array */
unsigned int startindex;
/* index to first entry beyond the displayed spots */
unsigned int stopindex;

void bandmap_show() {
    /*
     * display depending on filter state
     * - all bands on/off
     * - all mode  on/off
     * - dupes     on/off
     * - only Mults on/off
     *
     * If more entries to show than room in window, show around
     * current frequency
     *
     * mark entries according to age, source and worked state. Mark new multis
     * - new 	bright blue
     * - normal	blue
     * - aged	brown
     * - worked	small caps, grey
     * - new multi	mark with blue M between QRG and call
     * - self announced stations
     *   		small preceding letter for reporting station
     *   		star if reported by own station
     *
     * show own frequency as dashline in green color
     * - highlight actual spot if near own frequency
     *
     * Allow selection of one of the spots (switches to S&P)
     * - Ctrl-G as known
     * - '.' and cursor plus 'Enter' \Todo
     * - Test mouseclick..           \Todo
     *
     * '.' goes into map, shows help line above and supports
     * - cursormovement
     * - 'ESC' leaves mode
     * - 'Enter' selects spot
     * - 'B', 'D', 'M', 'O' switches filtering for band, dupes, mode
     *   and multiPlier on or off.
     */

    spot *data;
    int curx, cury;
    int bm_x, bm_y;
    int i, j;

    bm_init();

    /* do not add new spots to allspots during
     * - aging and
     * - filtering
     * furthermore do not allow call lookup as long as
     * filtered spot is build anew and display range is calculated
     * (spots array and display range needs to stay in sync) */
    pthread_mutex_lock(&bm_mutex);

    filter_spots();

    /* split bandmap into two parts below and above current QRG.
     * Give both both parts equal size.
     * If there are less spots then reserved in the half
     * give the remaining room to the other half.
     *
     * These results in maximized usage of the bandmap display while
     * trying to keep the actual frequency in the center.
     */
    unsigned int below_qrg = 0;
    unsigned int on_qrg = 0;

    const freq_t centerfrequency = bm_get_center(bandinx, trxmode);

    /* calc number of spots below your current QRG */
    for (i = 0; i < spots->len; i++) {
	data = g_ptr_array_index(spots, i);

	if (data->freq <= centerfrequency - TOLERANCE)
	    below_qrg++;
	else
	    break;
    }

    /* check if current QRG is on a spot */
    if (below_qrg < spots->len) {
	data = g_ptr_array_index(spots, below_qrg);

	if (!(data->freq > centerfrequency + TOLERANCE))
	    on_qrg = 1;
    }

    /* calc the index into the spot array of the first spot to show */
    {
	unsigned int max_below;
	unsigned int above_qrg = spots->len - below_qrg - on_qrg;

	if (above_qrg < ((NR_SPOTS - 1) / 2)) {
	    max_below = NR_SPOTS - above_qrg - 1;
	} else
	    max_below = NR_SPOTS / 2;

	startindex = (below_qrg < max_below) ? 0 : (below_qrg - max_below);
    }

    /* calculate the index+1 of the last spot to show */
    stopindex  = (spots->len < startindex + NR_SPOTS - (1 - on_qrg))
		 ? spots->len
		 : (startindex + NR_SPOTS - (1 - on_qrg));

    /* correct calculations if we have no rig frequency to show */
    if (!trx_control) {
	if (on_qrg) {
	    on_qrg = 0;
	} else {
	    stopindex += 1;
	}
	if (spots->len < stopindex)
	    stopindex = spots->len;
    }

    pthread_mutex_unlock(&bm_mutex);


    /* afterwards display filtered list around own QRG
     * from start- to stopindex */
    getyx(stdscr, cury, curx);		/* remember cursor */

    /* start in TOPLINE, column 0 */
    bm_y = TOPLINE;
    bm_x = 0;

    /* clear space for bandmap */
    attrset(COLOR_PAIR(CB_DUPE) | A_BOLD);

    move(bm_y, 0);			/* do not overwrite # frequency */
    for (j = 0; j < 67; j++)
	addch(' ');

    for (i = bm_y + 1; i < LASTLINE + 1; i++) {
	move(i, 0);
	for (j = 0; j < 80; j++)
	    addch(' ');
    }

    /* show info text */
    bm_show_info();

    /* show spots below QRG */
    for (i = startindex; i < below_qrg; i++) {
	move(bm_y, bm_x);
	show_spot(g_ptr_array_index(spots, i));
	next_spot_position(&bm_y, &bm_x);
    }

    /* show highlighted frequency marker or spot on QRG if rig control
     * is active */
    if (trx_control) {
	move(bm_y, bm_x);
	attrset(COLOR_PAIR(C_HEADER) | A_STANDOUT);
	if (!on_qrg) {
	    printw("%7.1f   %s", centerfrequency / 1000.0,  "============");
	} else {
	    show_spot_on_qrg(g_ptr_array_index(spots, below_qrg));
	}
	next_spot_position(&bm_y, &bm_x);
    }

    /* show spots above QRG */
    for (i = below_qrg + on_qrg; i < stopindex; i++) {
	move(bm_y, bm_x);
	show_spot(g_ptr_array_index(spots, i));
	next_spot_position(&bm_y, &bm_x);
    }

    attroff(A_BOLD);
    move(cury, curx);			/* reset cursor */

    refreshp();
}

/** allow control of bandmap features
 */
void bm_menu() {
    int curx, cury;
    char c = -1;
    int j;

    getyx(stdscr, cury, curx);		/* remember cursor */

    attrset(COLOR_PAIR(C_LOG) | A_STANDOUT);
    mvaddstr(13, 0, "  Toggle <B>and, <M>ode, <D>upes or <O>nly multi filter");
    printw(" | any other - leave ");

    c = toupper(key_get());
    switch (c) {
	case 'B':
	    bm_config.allband = !bm_config.allband;
	    break;

	case 'M':
	    bm_config.allmode = !bm_config.allmode;
	    break;

	case 'D':
	    bm_config.showdupes = !bm_config.showdupes;
	    break;

	case 'O':
	    bm_config.onlymults = !bm_config.onlymults;
	    break;
    }
    bandmap_show();		/* refresh display */

    move(13, 0);
    for (j = 0; j < 80; j++)
	addch(' ');

    move(cury, curx);
    refreshp();
}

static spot *copy_spot(spot *data) {
    spot *result = NULL;

    result = g_new0(spot, 1);
    result -> call = g_strdup(data -> call);
    result -> freq = data -> freq;
    result -> mode = data -> mode;
    result -> bandindex = data -> bandindex;
    result -> node = data -> node;
    result -> timeout = data -> timeout;
    result -> dupe = data -> dupe;
    result -> mult = data -> mult;
    result -> cqzone = data -> cqzone;
    result -> ctynr = data -> ctynr;
    result -> pfx = g_strdup(data -> pfx);

    return result;
}

/** Search partialcall in filtered bandmap
 *
 * Lookup given partial call in the list of filtered bandmap spots.
 * Return a copy of the first entry found (means with the lowest frequency).
 *
 * \param 	partialcall - part of call to look up
 * \return 	spot * structure with a copy of the found spot
 * 		or NULL if not found (You have to free the structure
 * 		after use).
 */
spot *bandmap_lookup(char *partialcall) {
    spot *result = NULL;

    if ((*partialcall != '\0') && (spots->len > 0)) {
	int i;

	pthread_mutex_lock(&bm_mutex);

	for (i = startindex; i < stopindex; i++) {
	    spot *data;
	    data = g_ptr_array_index(spots, i);

	    if (strstr(data->call, partialcall) != NULL) {

		/* copy data into a new Spot structure */
		result = copy_spot(data);

		break;
	    }
	}

	pthread_mutex_unlock(&bm_mutex);

    }
    return result;
}

/** Lookup next call in filtered spotlist
 *
 * Starting at given frequency lookup the array of filtered spots for
 * the next call up- or downwards.
 * Apply some headroom for frequency comparison (see problem with ORION rig
 * (Dec2011).
 * Returns a copy of the spot data or NULL if no such entry.
 *
 * \param 	upwards - lookup upwards if not 0
 * \param 	freq - frequency to start from
 *
 * \return 	spot * structure with a copy of the found spot
 * 		or NULL if not found (You have to free the structure
 * 		after use).
 */

spot *bandmap_next(bool upwards, freq_t freq) {

    if (spots->len == 0) {
	return NULL;
    }

    spot *result = NULL;

    pthread_mutex_lock(&bm_mutex);

    freq_t f0 = freq + (upwards ? 1 : -1) * (TOLERANCE / 2);

    for (int i = 0; i < spots->len; i++) {
	int index = (upwards ? i : spots->len - 1 - i);
	spot *data = g_ptr_array_index(spots, index);
	// spot must be above/below f0 depending on direction
	bool freq_ok = (upwards ? data->freq > f0 : data->freq < f0);

	if (freq_ok && (!bm_config.skipdupes || !data->dupe)) {
	    /* copy data into a new Spot structure */
	    result = copy_spot(data);
	    break;
	}
    }

    pthread_mutex_unlock(&bm_mutex);

    return result;
}

/** Search filtered bandmap for a spot near the given frequency
 *
 * Return the call found at that frequency or NULL if no spot found
 *
 * \param 	dest - place to put the call in
 * \param 	freq - the frequency where to look for a spot
 */
void get_spot_on_qrg(char *dest, freq_t freq) {

    *dest = '\0';

    if (spots->len > 0) {
	int i;

	pthread_mutex_lock(&bm_mutex);

	for (i = 0; i < spots->len; i++) {
	    spot *data;
	    data = g_ptr_array_index(spots, i);

	    if ((fabs(data->freq - freq) < TOLERANCE) &&
		    (!bm_config.skipdupes || !data->dupe)) {
		strcpy(dest, data->call);
		break;
	    }
	}

	pthread_mutex_unlock(&bm_mutex);

    }
}

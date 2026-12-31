/*
 * Tlf - contest logging program for amateur radio operators
 * Copyright (C) 2001-2002-2003-2004-2005 Rein Couperus <pa0r@amsat.org>
 * 		 2010-2014 Thomas Beierlein <tb@forth-ev.de>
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
/* ------------------------------------------------------------------------
 *
 * 		Log routine
 *
 ------------------------------------------------------------------------*/


#include <string.h>

#include "audio.h"
#include "background_process.h"
#include "cqww_simulator.h"
#include "callinput.h"
#include "clear_display.h"
#include "getctydata.h"
#include "getexchange.h"
#include "globalvars.h"
#include "keystroke_names.h"
#include "log_to_disk.h"
#include "printcall.h"
#include "recall_exchange.h"
#include "searchlog.h"		// Includes glib.h
#include "setcontest.h"
#include "sendbuf.h"
#include "sendqrg.h"
#include "sendspcall.h"
#include "set_tone.h"
#include "tlf.h"
#include "tlf_curses.h"
#include "ui_utils.h"
#include "cleanup.h"
#include "utils.h"

void refresh_comment(void);
void change_mode(void);
void resend_callsign(void);

static void log_qso() {
    log_to_disk(NULL);
    if (sprint_mode) {
	change_mode();
    }
    HideSearchPanel();
    clear_display();
    refreshp();
}

void logit(void) {
    extern int defer_store;

    int callreturn = 0;

    cleanup();
    clear_display();
    defer_store = 0;

    resume_background_process();	/* start it up */

    while (1) {
	printcall();

	if ((callreturn == 0) && (defer_store == 2))
	    callreturn = ' ';
	else
	    callreturn = callinput();

	if (sendqrg()) {
	    /* user entered frequency -> clear input field and restart loop */
	    current_qso.call[0] = '\0';
	    HideSearchPanel();
	    continue;
	}

	if ((trxmode == CWMODE || trxmode == DIGIMODE)
		&& (callreturn == '\n') && ctcomp) {
	    callreturn = BACKSLASH;
	    char *cq_zone = get_cqzone(current_qso.call);
	    strcpy(current_qso.comment, cq_zone);
	    g_free(cq_zone);
	}

	if ((callreturn == TAB || callreturn == SPACE)) {
	    callreturn = getexchange();
	}

	if (callreturn == '\n' && strlen(current_qso.call) >= 3) {
	    if ((current_qso.comment[0] == '\0') && iscontest
		    && !ctcomp && !CONTEST_IS(DXPED))
		defer_store = 0;

	    if ((cqmode == CQ) && iscontest
		    && (defer_store == 0)) {	/* CQ mode */
		send_standard_message(2);
		if (trxmode != CWMODE && trxmode != DIGIMODE) {
		    if (contest->exchange_serial)
			mvprintw(13, 29, "Serial number: %d", qsonum);
		    refreshp();
		}

		set_simulator_state(FINAL);

		if (CONTEST_IS(CQWW) || wazmult || itumult) {

		    if (recall_exchange() == -1) {
			if (itumult) {
			    char *itu_zone = get_ituzone(current_qso.call);
			    strcpy(current_qso.comment, itu_zone);	/* fill in the ITUzone */
			    g_free(itu_zone);
			} else {
			    char *cq_zone = get_cqzone(current_qso.call);
			    strcpy(current_qso.comment, cq_zone);	/* fill in the CQzone */
			    g_free(cq_zone);
			}
		    }

		    refresh_comment();
		}

		if (contest->recall_mult) {
		    recall_exchange();
		}

		defer_store = 1;
		callreturn = 0;
	    }

	    if ((cqmode == S_P) && iscontest
		    && (defer_store == 0)) {	/* S&P mode */

		if (CONTEST_IS(CQWW)) {
		    if (strlen(current_qso.comment) == 0 && recall_exchange() == -1) {
			char *cq_zone = get_cqzone(current_qso.call);
			strcpy(current_qso.comment, cq_zone);	/* fill in the zone */
			g_free(cq_zone);
		    }

		    refresh_comment();

		} else if (contest->recall_mult) {
		    recall_exchange();
		}

		if (trxmode == CWMODE || trxmode == DIGIMODE)
		    sendspcall();
		else {
		    vk_play_file(ph_message[5]);
		    if (contest->exchange_serial)
			mvprintw(13, 29, "Serial number: %d", qsonum);
		    refreshp();
		}

		defer_store = 1;
		callreturn = 0;
	    }

	    if (defer_store == 1) {
		defer_store++;
		callreturn = 0;
	    } else if (defer_store > 1) {
		if (cqmode == CQ && iscontest) {
		    resend_callsign();
		    send_standard_message(CQ_TU_MSG);	/* send cq return */
		    set_simulator_state(CALL);

		    defer_store = 0;

		}

		if ((cqmode == S_P) && iscontest) {
		    send_standard_message(SP_TU_MSG); /* send S&P return */

		    defer_store = 0;
		}

		log_qso();
	    }
	}

	if ((callreturn == BACKSLASH) && (*current_qso.call != '\0')) {
	    defer_store = 0;

	    log_qso();
	}
    }
}

/** reprint comment field */
void refresh_comment(void) {

    attron(modify_attr(COLOR_PAIR(NORMCOLOR)));

    mvaddstr(12, 54, spaces(contest->exchange_width));
    mvaddstr(12, 54, current_qso.comment);
}

void change_mode(void) {

    /* switch to other mode */
    if (cqmode == CQ) {
	cqmode = S_P;
    } else {
	cqmode = CQ;
    }

    /* and show new mode */
    show_header_line();
}

void resend_callsign() {
    if (sentcall[0] != 0 && strcmp(current_qso.call, sentcall) != 0) {
	char partial_call[CALL_SIZE + 1] = "";
	switch (resend_call) {
	    case RESEND_FULL:
		strcpy(partial_call, current_qso.call);
		break;
	    case RESEND_PARTIAL:
		get_partial_callsign(sentcall, current_qso.call, partial_call);
		break;
	    default:
		break;
	}
	if (partial_call[0] != '\0') {
	    strcat(partial_call, " ");  // append a space
	    sendmessage(partial_call);
	}
    }
    sentcall[0] = '\0';
}

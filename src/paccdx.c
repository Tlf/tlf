/*
 * Tlf - contest logging program for amateur radio operators
 * Copyright (C) 2001-2002-2003 Rein Couperus <pa0rct@amsat.org>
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


#include <string.h>

#include "getctydata.h"
#include "getpx.h"
#include "globalvars.h"
#include "tlf.h"
#include "bands.h"


int pacc_pa(void) {

    extern int zl_cty;
    extern int ja_cty;
    extern int py_cty;
    extern int ce_cty;
    extern int lu_cty;
    extern int vk_cty;
    extern int zs_cty;
    extern int ua9_cty;

    extern int pacc_qsos[10][10];

    int pxnr;
    /* FIXME: Initialisation is wrong as 0 is bandindex for 160m */
    int i = 0, j = 0, k;

    k = 1;

    switch (bandinx) {

	case BANDINDEX_160:
	case BANDINDEX_80:
	case BANDINDEX_40:
	case BANDINDEX_20:
	case BANDINDEX_15:
	case BANDINDEX_10:
	    i = inxes[bandinx];
	    j = bandinx;
	    break;
    }

    char *prefix = get_wpx_prefix(current_qso.call);
    pxnr = districtnumber(prefix);
    g_free(prefix);

    int ctynr = getctydata(current_qso.call);

    if (ctynr == w_cty) {

	if ((pacc_qsos[0][pxnr] & i) == 0) {
	    pacc_qsos[0][pxnr] = pacc_qsos[0][pxnr] | i;
	    countryscore[j]++;
	    addcallarea = 1;
	}
	k = 0;

    } else if (ctynr == ve_cty) {
	if ((pacc_qsos[1][pxnr] & i) == 0) {
	    pacc_qsos[1][pxnr] = pacc_qsos[1][pxnr] | i;
	    countryscore[j]++;
	    addcallarea = 1;
	}
	k = 0;

    } else if (ctynr == zl_cty) {
	if ((pacc_qsos[2][pxnr] & i) == 0) {
	    pacc_qsos[2][pxnr] = pacc_qsos[2][pxnr] | i;
	    countryscore[j]++;
	    addcallarea = 1;
	}
	k = 0;

    } else if (ctynr == ja_cty) {
	if ((pacc_qsos[3][pxnr] & i) == 0) {
	    pacc_qsos[3][pxnr] = pacc_qsos[3][pxnr] | i;
	    countryscore[j]++;
	    addcallarea = 1;
	}
	k = 0;

    } else if (ctynr == py_cty) {
	if ((pacc_qsos[4][pxnr] & i) == 0) {
	    pacc_qsos[4][pxnr] = pacc_qsos[4][pxnr] | i;
	    countryscore[j]++;
	    addcallarea = 1;
	}
	k = 0;

    } else if (ctynr == ce_cty) {
	if ((pacc_qsos[5][pxnr] & i) == 0) {
	    pacc_qsos[5][pxnr] = pacc_qsos[5][pxnr] | i;
	    countryscore[j]++;
	    addcallarea = 1;
	}
	k = 0;

    } else if (ctynr == lu_cty) {
	if ((pacc_qsos[6][pxnr] & i) == 0) {
	    pacc_qsos[6][pxnr] = pacc_qsos[6][pxnr] | i;
	    countryscore[j]++;
	    addcallarea = 1;
	}
	k = 0;

    } else if (ctynr == vk_cty) {
	if ((pacc_qsos[7][pxnr] & i) == 0) {
	    pacc_qsos[7][pxnr] = pacc_qsos[7][pxnr] | i;
	    countryscore[j]++;
	    addcallarea = 1;
	}
	k = 0;

    } else if (ctynr == zs_cty) {
	if ((pacc_qsos[8][pxnr] & i) == 0) {
	    pacc_qsos[8][pxnr] = pacc_qsos[8][pxnr] | i;
	    countryscore[j]++;
	    addcallarea = 1;
	}
	k = 0;

    } else if (ctynr == ua9_cty) {
	if ((pxnr == 9) || (pxnr == 0)) {
	    if ((pacc_qsos[9][pxnr] & i) == 0) {
		pacc_qsos[9][pxnr] = pacc_qsos[9][pxnr] | i;
//                      countryscore[j]++;
		addcallarea = 1;
	    }
	    k = 0;

	}
    } else {
	addcallarea = 0;
	k = 1;
    }

    return (k);
}

#include "test.h"

#include "../src/qtcutil.h"

// OBJECT ../src/qtcutil.o

/*
 * The tokens are placed between two guard areas, so that a write past
 * either end of the array is detected even without AddressSanitizer.
 */
#define GUARD_SIZE 32
#define GUARD_CHAR 'G'

static struct {
    char before[GUARD_SIZE];
    char tokens[3][QTC_RY_TOKEN_SIZE];
    char after[GUARD_SIZE];
} sandbox;

int setup_default(void **state) {
    memset(&sandbox, GUARD_CHAR, sizeof(sandbox));
    return 0;
}

static void check_guards(void) {
    for (int i = 0; i < GUARD_SIZE; i++) {
	assert_int_equal(sandbox.before[i], GUARD_CHAR);
	assert_int_equal(sandbox.after[i], GUARD_CHAR);
    }
}

static void check_split(const char *line, int exp_t, const char *exp0,
			const char *exp1, const char *exp2) {
    int t = qtc_split_ry_line(line, sandbox.tokens);

    check_guards();
    assert_int_equal(t, exp_t);
    assert_string_equal(sandbox.tokens[0], exp0);
    assert_string_equal(sandbox.tokens[1], exp1);
    assert_string_equal(sandbox.tokens[2], exp2);
}

void test_split_ry_line_simple(void **state) {
    check_split("1213 DL1ABC 123", 2, "1213", "DL1ABC", "123");
}

void test_split_ry_line_other_separators(void **state) {
    check_split("1213-DL1ABC;123", 2, "1213", "DL1ABC", "123");
    check_split("1213:DL1ABC  123", 2, "1213", "DL1ABC", "123");
}

void test_split_ry_line_empty(void **state) {
    check_split("", -1, "", "", "");
    check_split("  / ;", -1, "", "", "");
}

void test_split_ry_line_partial(void **state) {
    check_split("1213", 0, "1213", "", "");
    check_split("1213 DL1ABC", 1, "1213", "DL1ABC", "");
}

void test_split_ry_line_compound_call_2_parts(void **state) {
    check_split("1213 OH0/DL1ABC 123", 2, "1213", "OH0/DL1ABC", "123");
}

/* the callsign parts are joined in order, none of them is lost or repeated */
void test_split_ry_line_compound_call_3_parts(void **state) {
    check_split("1213 AB/CD1EF/P 123", 2, "1213", "AB/CD1EF/P", "123");
    check_split("1213 OH0/DL1ABC/P 123", 2, "1213", "OH0/DL1ABC/P", "123");
}

/* a 5th part is the last one used: it is the number, the rest is ignored */
void test_split_ry_line_too_many_parts(void **state) {
    check_split("1 A B C D E", 2, "1", "A/B/C", "D");
}

/* a callsign longer than the token is cut, not written past it */
void test_split_ry_line_long_compound_call(void **state) {
    check_split("1213 OH0/DL1ABCDE/QRP 123", 2, "1213", "OH0/DL1ABCDE/Q",
		"123");
}

/* every part is cut to QTC_RY_TOKEN_SIZE - 1 characters */
void test_split_ry_line_long_tokens(void **state) {
    check_split("1 2 3 4 AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA", 2,
		"1", "2/3/4", "AAAAAAAAAAAAAA");
    check_split("1 BBBBBBBBBBBBBBBBBBBBBBBBBBBBB 3 4", 2,
		"1", "BBBBBBBBBBBBBB", "4");
    check_split("111111111111111111111111111111111111111", 0,
		"11111111111111", "", "");
}

/* only the first 39 characters of the line are used */
void test_split_ry_line_long_line(void **state) {
    check_split("                                   1213 DL1ABC 123", 0,
		"1213", "", "");
}

/* tokens left over from an earlier call are cleared */
void test_split_ry_line_clears_tokens(void **state) {
    check_split("1213 DL1ABC 123", 2, "1213", "DL1ABC", "123");
    check_split("0815", 0, "0815", "", "");
}

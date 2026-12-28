// SPDX-License-Identifier: GPL-3.0-only
// The text fault list (apps/nbt-dash/page/fault_book.hpp): rows, heading and detail from a fault record with
// descriptions, as iDrive's list and detail screens show them.
#include "apps/nbt-dash/page/fault_book.hpp"
#include <stdio.h>
#include <string>

static int checks, failed;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

using dash_page::FaultBook;

static std::string rowOf(const FaultBook& b, unsigned r) {
    char text[dash_page::kRowText];
    b.rowText(r, text, sizeof text);
    return text;
}

static std::string detailOf(const FaultBook& b, unsigned r, unsigned long long now) {
    char text[dash_page::kDetailText];
    b.detail(r, now, text, sizeof text);
    return text;
}

static void testList() {
    const char* record =
        "F1 3 10000 4\n"
        "U 12 read 00 0 3\n"
        "D 123456 08 Stored one\n"
        "D 140101 89 Misfire cylinder 1\n"
        "D 2B3C4D 04\n"
        "U 13 refused 22 0 0\n"
        "U 18 unreachable 31 0 0\n"
        "U 40 silent 00 0 0\n";
    FaultBook b;
    CHECK(b.parse(record));
    CHECK(b.units() == 4 && b.rows() == 7);
    char heading[160];
    b.heading(10000 + 5 * 60 * 1000 + 500, heading, sizeof heading);
    CHECK(std::string(heading) == "Read 5 min ago. 3 fault codes.");
    CHECK(rowOf(b, 0) == "Engine: 3 fault codes");
    CHECK(rowOf(b, 1) == "140101  Misfire cylinder 1. Active now, warning lamp");   // active first
    CHECK(rowOf(b, 2) == "123456  Stored one. Stored");
    CHECK(rowOf(b, 3) == "2B3C4D  No description in the table. Pending");
    CHECK(rowOf(b, 4) == "Engine, second unit: refused the request (22 conditionsNotCorrect)");
    CHECK(rowOf(b, 5) == "Gearbox: not passed on by the head unit (31 requestOutOfRange)");
    CHECK(rowOf(b, 6) == "Control unit: no answer");
    CHECK(rowOf(b, 7).empty());
    unsigned u = 9;
    int code = 9;
    CHECK(b.row(1, u, code) && u == 0 && code == 0);   // the codes are sorted in place
    CHECK(b.row(4, u, code) && u == 1 && code == -1);
    CHECK(!b.row(7, u, code));
    // the detail of a code: its unit, its text, its state, all eight status bits
    const std::string d = detailOf(b, 1, 10000 + 2 * 3600 * 1000);
    CHECK(d.find("140101  Engine\nMisfire cylinder 1\nActive now, warning lamp. Read 2 h ago.\n") == 0);
    CHECK(d.find("\nFailing at this moment: yes") != std::string::npos);
    CHECK(d.find("\nConfirmed (stored in the fault memory): yes") != std::string::npos);
    CHECK(d.find("\nPending (not confirmed yet): no") != std::string::npos);
    CHECK(d.find("\nWarning lamp requested: yes") != std::string::npos);
    CHECK(d.find("\nStatus byte 89") != std::string::npos);
    // the detail of a unit row says what its state means
    CHECK(detailOf(b, 5, 10000).find("The head unit would not pass the request to this unit.") != std::string::npos);
    CHECK(detailOf(b, 99, 10000) == "This fault is no longer in the list.");
}

static void testEdges() {
    FaultBook b;
    char heading[160];
    b.heading(0, heading, sizeof heading);
    CHECK(std::string(heading).find("No fault scan yet") == 0);
    CHECK(!b.parse("garbage\n") && b.empty() && b.rows() == 0);
    CHECK(!b.parse("U 12 read 00 0 0\n") && b.empty());                 // no header
    CHECK(!b.parse("F1 1 5 1\nU 12 read 00 0 1\nD zz 08\n") && b.empty());
    CHECK(b.parse("F1 1 5 1\nU 12 read 00 0 0\n"));
    b.heading(5, heading, sizeof heading);
    CHECK(std::string(heading) == "Read just now. No fault codes listed.");
    CHECK(rowOf(b, 0) == "Engine: no fault codes");
    CHECK(b.parse("F1 1 5 1\nU 12 read 00 6 1\nD 111111 08\n"));
    CHECK(rowOf(b, 0) == "Engine: reply incomplete, 1 code listed");
    // more than 64 codes, and a text longer than the list keeps: both cut, nothing overruns
    std::string big = "F1 2 5 1\nU 12 read 00 1 70\n";
    for (int i = 0; i < 70; ++i) {
        char line[160];
        snprintf(line, sizeof line, "D %06X 08 %s\n", i, std::string(120, 'x').c_str());
        big += line;
    }
    CHECK(b.parse(big.c_str()));
    CHECK(b.rows() == 1 + 64);
    CHECK(rowOf(b, 0) == "Engine: more than 64 fault codes, the first 64 listed");
    CHECK(rowOf(b, 64).size() < size_t(dash_page::kRowText));
    // more units than the list keeps: the first four are listed
    std::string units = "F1 3 5 6\n";
    for (int i = 0; i < 6; ++i) {
        char line[40];
        snprintf(line, sizeof line, "U %02X read 00 0 1\nD 00000%d 08\n", 0x30 + i, i);
        units += line;
    }
    CHECK(b.parse(units.c_str()) && b.units() == 4 && b.rows() == 8);
    // a small output buffer is cut, not overrun
    char tiny[8];
    b.detail(1, 5, tiny, sizeof tiny);
    CHECK(std::string(tiny).size() == 7);
}

int main() {
    testList();
    testEdges();
    printf("%d fault list checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}

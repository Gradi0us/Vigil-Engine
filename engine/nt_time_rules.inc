// TIME_ZONE_INFORMATION uses minutes west of UTC. Keep rules explicit:
// games can convert timestamps from a server in another zone without
// changing the phone's zone or touching the global C runtime TZ state.
typedef struct {
    i32 bias;
    u16 standard_name[32];
    St standard_date;
    i32 standard_bias;
    u16 daylight_name[32];
    St daylight_date;
    i32 daylight_bias;
} GuestTzi;
_Static_assert(sizeof(GuestTzi) == 172, "Windows time-zone ABI");

static bool zone_cutover(St date, unsigned year, i64 *at) {
    if (!date.year) {
        // First, second, third, fourth, or last requested weekday of month.
        unsigned week = date.day;
        if (!week || week > 5 || date.dow > 6) return false;
        date.year = (u16)year;
        date.day = 1;
        if (!st_valid(&date)) return false;
        unsigned first = (unsigned)((days_from(year, date.month, 1) + 134775) % 7);
        date.day = (u16)(1 + (date.dow + 7 - first) % 7 + 7 * (week - 1));
        if (week == 5 && !st_valid(&date)) date.day -= 7;
    }
    if (!st_valid(&date)) return false;
    *at = (i64)st_ft(&date);
    return true;
}

static bool zone_adjust(u64 v, i64 minutes, u64 *out) {
    // Range-check before multiplying caller-supplied biases by 600M.
    if (v > INT64_MAX || minutes < -(i64)(v / 600000000) ||
        minutes > (i64)((INT64_MAX - v) / 600000000))
        return false;
    *out = v + (u64)(minutes * 600000000);
    return true;
}

static bool zone_convert(const GuestTzi *zone, const St *in, int dir, St *out) {
    u64 v = st_ft(in), shifted;
    i64 bias = zone->bias;
    if (zone->standard_date.month && zone->daylight_date.month) {
        i64 start, end;
        i64 standard = bias + zone->standard_bias, daylight = bias + zone->daylight_bias;
        // Given UTC, test each boundary on its pre-transition wall clock.
        // Given a local timestamp, Windows selects the daylight offset for
        // both the skipped spring hour and the repeated autumn hour.
        u64 wall_standard = v, wall_daylight = v;
        if (dir > 0 && (!zone_adjust(v, -standard, &wall_standard) ||
                        !zone_adjust(v, -daylight, &wall_daylight))) return false;
        unsigned year_standard = dir > 0 ? ft_st(wall_standard).year : in->year;
        unsigned year_daylight = dir > 0 ? ft_st(wall_daylight).year : in->year;
        if (!zone_cutover(zone->daylight_date, year_standard, &start) ||
            !zone_cutover(zone->standard_date, year_daylight, &end)) return false;
        bool after_start = (i64)wall_standard >= start, before_end = (i64)wall_daylight < end;
        // A southern summer crosses New Year. Compare recurring dates in
        // one year also when the two wall clocks straddle New Year.
        if (year_standard != year_daylight &&
            !zone->standard_date.year && !zone->daylight_date.year &&
            !zone_cutover(zone->standard_date, year_standard, &end)) return false;
        bool active = start < end ? after_start && before_end : after_start || before_end;
        bias = active ? daylight : standard;
    }
    if (!zone_adjust(v, -dir * bias, &shifted)) return false;
    St t = ft_st(shifted);
    if (!st_valid(&t)) return false;
    *out = t;
    return true;
}

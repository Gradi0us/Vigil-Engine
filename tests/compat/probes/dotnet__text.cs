// Chuỗi, định dạng số và ngày, đọc số, bảng mã, biểu thức chính quy của .NET.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

class Program
{
    static readonly string[] Sections = { "strings", "numbers", "floats", "parse", "dates", "encoding", "regex", "culture" };
    static readonly Action[] Bodies = { Strings, Numbers, Floats, Parse, Dates, Encodings, Regexes, Cultures };
    static readonly CultureInfo Inv = CultureInfo.InvariantCulture;

    static void Strings()
    {
        string s = "Hello, World";
        Line("sub", s.Substring(7) + "|" + s.Substring(0, 5));
        Line("index", s.IndexOf('o') + "," + s.LastIndexOf('o') + "," + s.IndexOf("World", StringComparison.Ordinal) + "," + s.IndexOf("zz", StringComparison.Ordinal) + "," + s.IndexOfAny(new[] { 'W', ',' }));
        Line("replace", s.Replace("l", "LL") + "|" + s.Replace('o', '0') + "|" + "aaaa".Replace("aa", "b"));
        Line("split", string.Join("|", "a,b,,c".Split(',')) + " " + string.Join("|", "a,b,,c".Split(new[] { ',' }, StringSplitOptions.RemoveEmptyEntries)));
        Line("split_count", string.Join("|", "a,b,,c".Split(new[] { ',' }, 2)) + " " + string.Join("|", "a--b-c".Split(new[] { "--", "-" }, StringSplitOptions.None)));
        Line("split_ws", string.Join("|", " a \t b\nc ".Split((char[])null, StringSplitOptions.RemoveEmptyEntries)));
        Line("trim", "[" + "  x y \t".Trim() + "][" + "xxaxx".Trim('x') + "][" + "xxaxx".TrimStart('x') + "][" + "xxaxx".TrimEnd('x') + "][" + "\u00a0\u2003a\u3000".Trim() + "]");
        Line("pad", "[" + "ab".PadLeft(5) + "][" + "ab".PadRight(5, '.') + "][" + "abc".PadLeft(2) + "]");
        Line("case", "MixEd ÀÉ ß i".ToUpperInvariant() + "|" + "MixEd ÀÉ I".ToLowerInvariant());
        Line("insert_remove", "abcdef".Insert(3, "-").Remove(1, 2) + "|" + "abcdef".Remove(4));
        Line("compare_ordinal", Math.Sign(string.CompareOrdinal("a", "B")) + "," + Math.Sign(string.CompareOrdinal("a", "ab")) + "," + Math.Sign(string.Compare("a", "A", StringComparison.OrdinalIgnoreCase)));
        Line("compare_culture", Math.Sign(string.Compare("a", "B", StringComparison.InvariantCulture)) + "," + Math.Sign(string.Compare("a", "A", StringComparison.InvariantCulture)) + "," + Math.Sign(string.Compare("co-op", "coop", StringComparison.InvariantCulture)) + "," + Math.Sign(string.Compare("é", "f", StringComparison.InvariantCulture)));
        var w = new[] { "banana", "Apple", "cherry", "apple", "Éclair", "eclair", "Zoo", "_x", "10", "9" };
        Array.Sort(w, StringComparer.InvariantCulture); Line("sort_culture", string.Join(" ", w));
        Array.Sort(w, StringComparer.Ordinal); Line("sort_ordinal", string.Join(" ", w));
        Array.Sort(w, StringComparer.OrdinalIgnoreCase); Line("sort_ignorecase", string.Join(" ", w));
        Line("starts", "Hello".StartsWith("he", StringComparison.OrdinalIgnoreCase) + "," + "Hello".StartsWith("he", StringComparison.Ordinal) + "," + "Hello".EndsWith("LO", StringComparison.InvariantCultureIgnoreCase) + "," + "x".StartsWith(""));
        Line("equals", object.ReferenceEquals("lit", "l" + "it") + "," + object.ReferenceEquals(string.Intern(new string('q', 3)), "qqq") + "," + ("a" == new string('a', 1)));
        Line("isnull", string.IsNullOrEmpty("") + "," + string.IsNullOrWhiteSpace(" \t\n") + "," + string.IsNullOrWhiteSpace("a"));
        Line("concat", string.Concat("a", null, 1, 'c', 2.5) + "|" + string.Concat(new[] { "x", null, "y" }) + "|" + string.Join("-", 1, 2, null, "z"));
        Line("format", string.Format(Inv, "{0,5}|{0,-5}|{1:X4}|{{}}|{2:0.00}|{3}", 42, 255, 3.14159, null));
        Line("format_many", string.Format(Inv, "{4}{3}{2}{1}{0}", 1, 'b', "c", true, 5L));
        Try("format_bad", () => string.Format("{0} {1}", 1));
        Try("format_bad2", () => string.Format("{0", 1));
        Try("substring_bad", () => "abc".Substring(4));
        Try("null_replace", () => "abc".Replace("", "x"));
        Line("surrogate", "a\U0001F600b".Length + "," + char.IsSurrogatePair("a\U0001F600b", 1) + "," + char.ConvertToUtf32("a\U0001F600b", 1).ToString("X") + "," + new StringInfo("a\U0001F600e\u0301").LengthInTextElements);
        Line("normalize", "é".Normalize(NormalizationForm.FormD).Length + "," + "e\u0301".Normalize().Length + "," + "ﬁ".Normalize(NormalizationForm.FormKC) + "," + "Việt".IsNormalized());
        Line("chars", char.IsLetter('đ') + "," + char.IsDigit('٣') + "," + char.IsNumber('½') + "," + char.IsPunctuation('!') + "," + char.IsSymbol('+') + "," + char.IsWhiteSpace('\u2028') + "," + char.IsUpper('Đ') + "," + char.GetUnicodeCategory('€') + "," + char.GetNumericValue('½').ToString(Inv));
        var sb = new StringBuilder("abc", 4);
        sb.Append(1).Append(2.5).Append('x', 3).AppendFormat("{0:D3}", 7).AppendLine().Insert(1, "--").Replace("x", "yz").Remove(0, 2); sb[0] = '#'; sb.Length -= 1;
        Line("builder", sb.ToString() + "|" + sb.Length + "|" + sb.Capacity.CompareTo(sb.Length));
        var big = new StringBuilder(); for (int i = 0; i < 5000; i++) big.Append(i);
        Line("builder_big", big.Length + "," + big.ToString(10000, 8) + "," + big.Equals(new StringBuilder(big.ToString())));
        Line("copyto", new string("hello".ToCharArray(1, 3)) + "," + new string('z', 0).Length + "," + "abc".CompareTo("abd") + "," + "xyz".Contains("yz"));
        Line("enum_chars", string.Join(",", "abcabc".Where(c => c != 'b').Distinct()) + "|" + new string("hello".Reverse().ToArray()));
    }

    static void Numbers()
    {
        foreach (string f in new[] { "G", "D", "D6", "X", "x8", "N", "N0", "F2", "E3", "C", "P1", "R0", "#,##0", "0000", "#.##", "+0;-0;zero", "0%", "00-00", "#,#,,.0" })
            foreach (int v in new[] { 0, 1234567, -42 })
                Try("int_" + f + "_" + v, () => v.ToString(f, Inv));
        Line("bytes", ((byte)200).ToString("X2") + "," + ((sbyte)-1).ToString("X") + "," + ((short)-2).ToString("X") + "," + long.MinValue + "," + ulong.MaxValue + "," + long.MinValue.ToString("X") + "," + ulong.MaxValue.ToString("N0", Inv));
        Line("convert_base", Convert.ToString(-5, 2).Length + "," + Convert.ToString(255, 8) + "," + Convert.ToString(255, 16) + "," + Convert.ToInt32("ff", 16) + "," + Convert.ToInt32("1010", 2) + "," + Convert.ToString((short)-1, 16));
        decimal d = 1234.5600m;
        Line("decimal", d.ToString(Inv) + "," + (d * 2).ToString(Inv) + "," + (d / 3).ToString(Inv) + "," + decimal.Round(2.5m) + "," + decimal.Round(3.5m) + "," + decimal.Truncate(-2.7m) + "," + decimal.Floor(-2.7m) + "," + (1m / 3m).ToString(Inv));
        Line("decimal_fmt", d.ToString("N1", Inv) + "," + d.ToString("C", Inv) + "," + d.ToString("E2", Inv) + "," + d.ToString("G3", Inv) + "," + decimal.MaxValue.ToString(Inv) + "," + (-0.00m).ToString(Inv));
        Line("decimal_bits", string.Join(",", decimal.GetBits(-1.23456789012345678901234m).Select(x => x.ToString("x8"))));
        Try("decimal_overflow", () => { decimal x = decimal.MaxValue; return x + 1; });
        Try("decimal_divzero", () => d / decimal.Zero);
        Line("decimal_misc", (decimal)1.1 + "," + (decimal)1.1f + "," + (int)3.99m + "," + (double)0.1m + "," + (7.5m % 2m) + "," + decimal.Compare(1.0m, 1.00m) + "," + 1.0m.GetHashCode().Equals(1.00m.GetHashCode()));
        Line("bigint_mul", (long.MaxValue / 3 * 2) + "," + unchecked(long.MaxValue * 3) + "," + (-7 / 2) + "," + (-7 % 2) + "," + (-7 >> 1) + "," + (unchecked((uint)-7) >> 1));
        Line("convert_round", Convert.ToInt32(2.5) + "," + Convert.ToInt32(3.5) + "," + Convert.ToInt32(-2.5) + "," + Convert.ToByte('A') + "," + Convert.ToBoolean("TRUE") + "," + Convert.ToInt32(true) + "," + Convert.ToDouble("1e3", Inv));
        Try("convert_overflow", () => Convert.ToByte(300));
        Try("convert_badcast", () => Convert.ToDateTime(5));
        Try("cast_overflow", () => { object o = 5; return (long)o; });
        Try("checked", () => { int i = int.MaxValue; return checked(i + 1); });
        Try("divzero", () => { int i = 0; return 5 / i; });
        Try("min_div", () => { int i = -1; return int.MinValue / i; });
    }

    static void Floats()
    {
        double[] v = { 0, 1, -1.5, 0.1, 1.0 / 3, 1e15, 1e16, 123456789012345678, 1e-5, 1e-4, 5e-324, double.MaxValue, Math.PI, 2.5, 100, double.NaN, double.PositiveInfinity, double.NegativeInfinity };
        for (int i = 0; i < v.Length; i++)
        {
            double x = v[i];
            Line("dbl_" + i, x.ToString(Inv) + " " + x.ToString("R", Inv) + " " + x.ToString("G17", Inv) + " " + x.ToString("F3", Inv).Length + " " + x.ToString("E", Inv) + " " + x.ToString("0.###", Inv).Length);
        }
        float[] g = { 0.1f, 1f / 3, 16777216f, 16777217f, 3.4028235e38f, 1.4e-45f, 1e7f, 123456.789f };
        for (int i = 0; i < g.Length; i++) Line("flt_" + i, g[i].ToString(Inv) + " " + g[i].ToString("R", Inv) + " " + g[i].ToString("G9", Inv) + " " + ((double)g[i]).ToString("R", Inv));
        Line("fmt", 1234.5678.ToString("N2", Inv) + "|" + 0.256.ToString("P", Inv) + "|" + 1234.5678.ToString("#,##0.00;(#,##0.00)", Inv) + "|" + (-1234.5678).ToString("#,##0.00;(#,##0.00)", Inv) + "|" + 12.0.ToString("00.0#", Inv) + "|" + 1e10.ToString("0.0e+00", Inv) + "|" + 0.5.ToString("#.##", Inv) + "|" + (-0.001).ToString("0.00", Inv));
        Line("round", Math.Round(2.5) + "," + Math.Round(3.5) + "," + Math.Round(-2.5) + "," + Math.Round(2.345, 2).ToString(Inv) + "," + Math.Round(2.5, MidpointRounding.AwayFromZero) + "," + Math.Floor(-1.5) + "," + Math.Ceiling(-1.5) + "," + Math.Truncate(-1.7));
        Line("math", (Math.Sin(1) * 1e6).ToString("F0", Inv) + "," + (Math.Atan2(1, -1) * 1e6).ToString("F0", Inv) + "," + (Math.Pow(2, 0.5) * 1e6).ToString("F0", Inv) + "," + (Math.Log(10) * 1e6).ToString("F0", Inv) + "," + Math.Log10(1000) + "," + (Math.Exp(1) * 1e6).ToString("F0", Inv) + "," + Math.IEEERemainder(10, 3) + "," + 10.5 % 3 + "," + Math.Log(8, 2));
        Line("nan", (double.NaN == double.NaN) + "," + double.NaN.Equals(double.NaN) + "," + double.NaN.CompareTo(1.0) + "," + (double.NaN < 1) + "," + Math.Max(double.NaN, 1) + "," + Math.Min(1f, float.NaN) + "," + Math.Sign(-3.0));
        Try("sign_nan", () => Math.Sign(double.NaN));
        Line("conv", (int)-1.9 + "," + unchecked((byte)300.7) + "," + (long)1e18 + "," + (float)1e40 + "," + (uint)3e9 + "," + (double)ulong.MaxValue);
        Line("bits", BitConverter.DoubleToInt64Bits(-0.0).ToString("X") + "," + BitConverter.ToString(BitConverter.GetBytes(1.5f)) + "," + BitConverter.ToDouble(new byte[] { 0, 0, 0, 0, 0, 0, 0xF0, 0x3F }, 0) + "," + (1 / -0.0) + "," + (-0.0).ToString(Inv));
        double sum = 0; for (int i = 1; i <= 1000; i++) sum += 1.0 / i; Line("sum", sum.ToString("R", Inv));
        float fs = 0; for (int i = 1; i <= 1000; i++) fs += 0.1f; Line("fsum", ((double)fs).ToString("F6", Inv));
    }

    static void Parse()
    {
        Line("int", int.Parse(" -12 ") + "," + int.Parse("1,234", NumberStyles.AllowThousands, Inv) + "," + int.Parse("FF", NumberStyles.HexNumber) + "," + int.Parse("(5)", NumberStyles.AllowParentheses, Inv) + "," + int.Parse("+7"));
        foreach (string s in new[] { "", "abc", "2147483648", "-2147483648", "1.5", "1e3", " 7", "0x10", "--1", "١" })
        {
            string t = s; int r;
            bool ok = int.TryParse(t, NumberStyles.Integer, Inv, out r); Line("tryint_" + t.Trim(), ok + "," + r);
            Try("parseint_" + t.Trim(), () => int.Parse(t, Inv));
        }
        foreach (string s in new[] { "1.5", "-1e-3", ".5", "5.", "1,234.5", "NaN", "Infinity", "-Infinity", "1e400", "1e-400", "0.1000000000000000055511151231257827", "9007199254740993", "1.7976931348623157E+308", "4.9e-324", "12abc" })
        {
            string t = s; Try("dbl_" + t, () => double.Parse(t, Inv).ToString("R", Inv));
        }
        Try("float", () => float.Parse("0.1", Inv).ToString("R", Inv) + "," + float.Parse("16777217", Inv).ToString("R", Inv));
        Try("float_big", () => float.Parse("1e39", Inv));
        Try("decimal", () => decimal.Parse("-1,234.5600", Inv) + "," + decimal.Parse("1e3", NumberStyles.Float, Inv) + "," + decimal.Parse("$5.50", NumberStyles.Currency, new CultureInfo("en-US")));
        Try("bool", () => bool.Parse(" true ") + "," + bool.Parse("False"));
        Try("bool_bad", () => bool.Parse("1"));
        Try("byte_over", () => byte.Parse("256"));
        Try("null", () => int.Parse(null));
        Try("guid", () => new Guid("{00112233-4455-6677-8899-AABBCCDDEEFF}").ToString() + "," + Guid.Parse("00112233445566778899aabbccddeeff").ToString("X"));
        Try("guid_bad", () => new Guid("1234"));
        Try("enum", () => (DayOfWeek)Enum.Parse(typeof(DayOfWeek), "monday", true) + "," + Enum.Parse(typeof(AttributeTargets), "Class, Struct") + "," + Enum.Parse(typeof(DayOfWeek), "42"));
        Try("enum_bad", () => Enum.Parse(typeof(DayOfWeek), "nope"));
        Try("version", () => new Version("1.2.3.4").CompareTo(new Version(1, 2, 4)) + "," + new Version("1.2") + "," + new Version("1.2").Build + "," + Version.Parse("10.0.19041").ToString(2));
        Try("uri", () => { var u = new Uri("http://user@Example.com:8080/a/../b%20c?q=1#f"); return u.Host + "|" + u.Port + "|" + u.AbsolutePath + "|" + u.Query + "|" + u.Fragment + "|" + u.AbsoluteUri; });
        Try("uri_rel", () => new Uri(new Uri("http://h/x/y"), "../z?k=v") + "|" + Uri.EscapeDataString("a b&c=đ/") + "|" + Uri.UnescapeDataString("%C4%91+%2F"));
        Try("message", () => { try { return int.Parse("x"); } catch (FormatException e) { return e.Message; } });
        Try("message_over", () => { try { return int.Parse("99999999999"); } catch (OverflowException e) { return e.Message; } });
    }

    static void Dates()
    {
        var d = new DateTime(2024, 2, 29, 13, 5, 9, 78, DateTimeKind.Utc);
        foreach (string f in new[] { "d", "D", "f", "F", "g", "G", "m", "o", "R", "s", "t", "T", "u", "U", "y", "yyyy-MM-dd HH:mm:ss.fff", "ddd dd MMM yy h:m:s tt", "dddd MMMM %d", "HH'h'mm", "yyyyMMddTHHmmssZ", "FFFFFFF", "ss.FF", "gg", "zzz", "%K", "h:mm t" })
        {
            string q = f; if (q == "zzz") continue; // múi giờ của máy
            Try("fmt_" + q, () => d.ToString(q, Inv));
        }
        Try("fmt_bad", () => d.ToString("q", Inv));
        var us = new CultureInfo("en-US");
        Line("us", d.ToString(us) + "|" + d.ToString("D", us) + "|" + d.ToString("d", us) + "|" + d.ToString("t", us) + "|" + d.ToString("y", us) + "|" + d.ToString("m", us));
        Line("add", d.AddYears(1).ToString("s") + "," + d.AddMonths(12).ToString("s") + "," + d.AddMonths(-1).ToString("s") + "," + d.AddDays(1.5).ToString("s") + "," + d.AddTicks(-1).Ticks);
        Line("props", d.DayOfWeek + "," + d.DayOfYear + "," + d.Ticks + "," + d.TimeOfDay + "," + d.Date.ToString("s") + "," + d.Kind + "," + DateTime.IsLeapYear(1900) + "," + DateTime.DaysInMonth(2023, 2));
        Line("diff", (d - new DateTime(2000, 1, 1)).ToString() + "," + (d - new DateTime(2000, 1, 1)).TotalHours.ToString("F4", Inv) + "," + d.CompareTo(DateTime.MinValue) + "," + (d == d.AddTicks(0)));
        Line("filetime", d.ToFileTimeUtc() + "," + DateTime.FromFileTimeUtc(130000000000000000).ToString("o") + "," + d.ToOADate().ToString("R", Inv) + "," + DateTime.FromOADate(45000.25).ToString("s") + "," + d.ToBinary());
        foreach (string s in new[] { "2024-02-29", "2024-02-29T13:05:09Z", "02/29/2024 1:05 PM", "29 Feb 2024", "Thu, 29 Feb 2024 13:05:09 GMT", "2023-02-29", "13:05", "2024-02-29T13:05:09.1234567+02:00", "junk", "February 2024" })
        {
            string q = s; if (q == "13:05") continue; // phụ thuộc ngày chạy
            Try("parse_" + q.Replace(" ", "_"), () => { var r = DateTime.Parse(q, Inv, DateTimeStyles.AdjustToUniversal | DateTimeStyles.AssumeUniversal); return r.ToString("o") + " " + r.Kind; });
        }
        Try("exact", () => DateTime.ParseExact("20240229 130509", "yyyyMMdd HHmmss", Inv).ToString("s") + "," + DateTime.ParseExact("1/2/24", new[] { "d/M/yy", "yyyy" }, Inv, DateTimeStyles.None).ToString("s"));
        Try("exact_bad", () => DateTime.ParseExact("2024-2-29", "yyyy-MM-dd", Inv));
        Try("range", () => new DateTime(2023, 2, 29));
        Try("overflow", () => DateTime.MaxValue.AddDays(1));
        var t = new TimeSpan(1, 2, 3, 4, 5);
        Line("span", t + "|" + t.ToString("g", Inv) + "|" + t.ToString("G", Inv) + "|" + t.ToString(@"hh\:mm\:ss\.fff") + "|" + t.Negate() + "|" + TimeSpan.FromSeconds(1.0005) + "|" + TimeSpan.Zero + "|" + TimeSpan.FromMinutes(90.5));
        Try("span_parse", () => TimeSpan.Parse("1.02:03:04.5").TotalSeconds.ToString("R", Inv) + "," + TimeSpan.Parse("12:30") + "," + TimeSpan.Parse("-3") + "," + TimeSpan.ParseExact("05:06", @"mm\:ss", Inv));
        Try("span_bad", () => TimeSpan.Parse("25:00"));
        var o = new DateTimeOffset(2024, 2, 29, 13, 5, 9, TimeSpan.FromHours(7));
        Line("offset", o.ToString(Inv) + "|" + o.ToString("o") + "|" + o.UtcDateTime.ToString("s") + "|" + o.ToOffset(TimeSpan.Zero).ToString("u") + "|" + o.Equals(o.ToUniversalTime()) + "|" + o.EqualsExact(o.ToUniversalTime()));
        Line("calendar", Inv.Calendar.GetWeekOfYear(d, CalendarWeekRule.FirstFourDayWeek, DayOfWeek.Monday) + "," + new JulianCalendar().GetDayOfMonth(d) + "," + new HijriCalendar().GetYear(d) + "," + new ThaiBuddhistCalendar().GetYear(d) + "," + new JapaneseCalendar().GetYear(d) + "," + new HebrewCalendar().GetYear(d));
        Line("utc_zone", TimeZoneInfo.Utc.Id + "," + TimeZoneInfo.ConvertTimeToUtc(d).ToString("s") + "," + TimeZoneInfo.Utc.BaseUtcOffset);
        Try("zone_east", () => { var z = TimeZoneInfo.FindSystemTimeZoneById("Eastern Standard Time"); return z.BaseUtcOffset + "," + TimeZoneInfo.ConvertTimeFromUtc(new DateTime(2024, 7, 1, 12, 0, 0), z).ToString("s") + "," + TimeZoneInfo.ConvertTimeFromUtc(new DateTime(2024, 1, 1, 12, 0, 0), z).ToString("s") + "," + z.IsDaylightSavingTime(new DateTime(2024, 7, 1)); });
        Try("zone_bad", () => TimeZoneInfo.FindSystemTimeZoneById("Nowhere"));
    }

    static string Hex(byte[] b) { return BitConverter.ToString(b).Replace("-", ""); }

    static void Encodings()
    {
        const string s = "Aé€\U0001F600đ";
        foreach (string n in new[] { "utf-8", "utf-16", "utf-16BE", "utf-32", "utf-7", "us-ascii", "iso-8859-1", "windows-1252", "windows-1258", "windows-1251", "shift_jis", "gb2312", "euc-kr", "big5", "ibm437", "gb18030" })
        {
            string q = n;
            Try("enc_" + q, () => { var e = Encoding.GetEncoding(q); return e.CodePage + " " + e.WebName + " " + e.IsSingleByte + " " + Hex(e.GetBytes(s)) + " " + Hex(e.GetPreamble()) + " " + e.GetMaxByteCount(10); });
            Try("round_" + q, () => { var e = Encoding.GetEncoding(q); return e.GetString(e.GetBytes("Abc-123")) + " " + e.GetCharCount(e.GetBytes(s)); });
        }
        Try("enc_name", () => Encoding.UTF8.EncodingName + "|" + Encoding.ASCII.EncodingName + "|" + Encoding.GetEncoding(1252).EncodingName);
        Try("enc_unknown", () => Encoding.GetEncoding("no-such"));
        Line("jis", Encoding.GetEncoding(932).GetString(new byte[] { 0x83, 0x51, 0x81, 0x5B, 0x83, 0x80, 0xB1 }));
        Line("bad_utf8", Encoding.UTF8.GetString(new byte[] { 0x41, 0xFF, 0xC3, 0x28, 0xE2, 0x82, 0x42, 0xF0, 0x9F }));
        Try("strict_utf8", () => new UTF8Encoding(false, true).GetString(new byte[] { 0xC3, 0x28 }));
        Try("strict_ascii", () => Encoding.GetEncoding("us-ascii", EncoderFallback.ExceptionFallback, DecoderFallback.ExceptionFallback).GetBytes("é"));
        Try("fallback", () => Encoding.ASCII.GetString(Encoding.GetEncoding("us-ascii", new EncoderReplacementFallback("[x]"), new DecoderReplacementFallback("!")).GetBytes("aéb")));
        Line("lone_surrogate", Hex(Encoding.UTF8.GetBytes("\ud800a")) + "," + Hex(Encoding.Unicode.GetBytes("\ud800a")));
        var dec = Encoding.UTF8.GetDecoder(); var c = new char[8]; int k = dec.GetChars(new byte[] { 0xE1, 0xBB }, 0, 2, c, 0); int m = dec.GetChars(new byte[] { 0x87, 0x74 }, 0, 2, c, k);
        Line("decoder_split", k + "," + m + "," + new string(c, 0, k + m));
        Line("base64", Convert.ToBase64String(Encoding.UTF8.GetBytes("Việt Nam!")) + "," + Hex(Convert.FromBase64String(" AQID\r\nBA== ")));
        Try("base64_bad", () => Convert.FromBase64String("A*=="));
        Line("base64_lines", Convert.ToBase64String(new byte[80], Base64FormattingOptions.InsertLineBreaks).Length);
        Line("default", Encoding.Default.CodePage + "," + Encoding.Default.WebName);
    }

    static void Regexes()
    {
        var m = Regex.Match("John Smith <js@x.org>, Ann <a@b.c>", @"(?<name>\w+)\s*<(?<mail>[^>]+)>");
        Line("match", m.Success + "," + m.Index + "," + m.Groups["name"].Value + "," + m.Groups["mail"] + "," + m.NextMatch().Value);
        Line("matches", string.Join("|", Regex.Matches("a1b22c333", @"\d+").Cast<Match>().Select(x => x.Index + ":" + x.Value)));
        Line("replace", Regex.Replace("2024-02-29", @"(\d+)-(\d+)-(\d+)", "$3/$2/$1 $$ $&") + "|" + Regex.Replace("abc", ".", x => char.ToUpper(x.Value[0]) + "."));
        Line("split", string.Join("|", Regex.Split("a, b;c", @"[,;]\s*")) + " " + string.Join("|", Regex.Split("a1b2c", @"(\d)")));
        Line("options", Regex.IsMatch("HELLO", "hello", RegexOptions.IgnoreCase) + "," + Regex.Matches("a\nb\nc", "^.$", RegexOptions.Multiline).Count + "," + Regex.Match("a\nb", "a.b", RegexOptions.Singleline).Length + "," + Regex.IsMatch("ab", "a b # chú thích", RegexOptions.IgnorePatternWhitespace));
        Line("lazy", Regex.Match("<a><b>", "<.+?>").Value + "," + Regex.Match("<a><b>", "<.+>").Value + "," + Regex.Match("foobar", "foo(?=bar)").Value + "," + Regex.Match("price 50", @"(?<=price )\d+").Value + "," + Regex.IsMatch("foobaz", "foo(?!baz)"));
        Line("backref", Regex.Match("say hello hello now", @"\b(\w+) \1\b").Value + "," + Regex.IsMatch("abcabc", @"^(abc)\1$") + "," + Regex.Match("((a)(b))", @"\((?>[^()]+|\((?<d>)|\)(?<-d>))*(?(d)(?!))\)").Value);
        Line("captures", string.Join(",", Regex.Match("aXbXc", @"(?:(\w)X?)+").Groups[1].Captures.Cast<Capture>().Select(x => x.Value)));
        Line("compiled", new Regex(@"^(\d{3})-(\d{4})$", RegexOptions.Compiled).Match("555-1234").Groups[2].Value + "," + string.Join(",", new Regex("(?<x>a)(b)").GetGroupNames()));
        Line("escape", Regex.Escape("a.b*c[d]") + "," + Regex.Unescape(@"\.\t") + "," + Regex.IsMatch("Việt", @"^\w+$") + "," + Regex.IsMatch("é", @"\p{Ll}") + "," + Regex.Replace("aAbB", @"[a-z-[b]]", "."));
        Line("righttoleft", Regex.Match("12 34 56", @"\d+", RegexOptions.RightToLeft).Value);
        Try("bad", () => new Regex("(a"));
    }

    static void Cultures()
    {
        foreach (string n in new[] { "en-US", "de-DE", "fr-FR", "vi-VN", "ja-JP", "tr-TR", "ru-RU" })
        {
            string q = n;
            Try("nfi_" + q, () => { var c = new CultureInfo(q); var f = c.NumberFormat; return c.LCID + "," + c.TwoLetterISOLanguageName + "," + c.EnglishName + "," + f.NumberDecimalSeparator + "," + f.NumberGroupSeparator + "," + f.CurrencySymbol; });
            Try("num_" + q, () => (-1234567.891).ToString("N2", new CultureInfo(q)));
            Try("date_" + q, () => new DateTime(2024, 2, 29).ToString("d", new CultureInfo(q)));
            Try("month_" + q, () => new CultureInfo(q).DateTimeFormat.GetMonthName(3) + "," + new CultureInfo(q).DateTimeFormat.GetDayName(DayOfWeek.Sunday) + "," + new CultureInfo(q).DateTimeFormat.FirstDayOfWeek);
        }
        Line("turkish", "title".ToUpper(new CultureInfo("tr-TR")) + "," + "TITLE".ToLower(new CultureInfo("tr-TR")) + "," + "title".ToUpper(Inv));
        Line("title", new CultureInfo("en-US").TextInfo.ToTitleCase("hello WORLD war and peace"));
        Try("bad", () => new CultureInfo("xx-invalid-zz1"));
        Line("inv", Inv.Name.Length + "," + Inv.LCID + "," + Inv.IsNeutralCulture + "," + new CultureInfo("en").IsNeutralCulture + "," + CultureInfo.CreateSpecificCulture("en").Name + "," + new CultureInfo("en-US").Parent.Name);
        Line("current", CultureInfo.CurrentCulture.Name + "," + CultureInfo.CurrentUICulture.Name);
        Line("compareinfo", Inv.CompareInfo.IndexOf("abcÉd", "é", CompareOptions.IgnoreCase) + "," + Inv.CompareInfo.IndexOf("resume", "ré", CompareOptions.IgnoreNonSpace) + "," + Inv.CompareInfo.Compare("ａ", "a", CompareOptions.IgnoreWidth) + "," + Inv.CompareInfo.Compare("か", "カ", CompareOptions.IgnoreKanaType) + "," + Inv.CompareInfo.IsPrefix("Straße", "stras", CompareOptions.IgnoreCase));
        var r = new RegionInfo("US"); Line("region", r.EnglishName + "," + r.ISOCurrencySymbol + "," + r.IsMetric + "," + r.ThreeLetterISORegionName);
    }

    static void Line(string name, object value)
    {
        string s = value == null ? "null" : Convert.ToString(value, CultureInfo.InvariantCulture);
        var b = new StringBuilder();
        foreach (char c in s) if (c < ' ' || c > '~') b.Append("\\u" + ((int)c).ToString("x4")); else b.Append(c);
        Console.WriteLine(name + " = " + b);
    }

    static void Try(string name, Func<object> f)
    {
        try { Line(name, f()); }
        catch (Exception e) { Line(name, "ném " + e.GetType().FullName); }
    }

    static int Main(string[] args)
    {
        Console.OutputEncoding = new UTF8Encoding(false);
        if (args.Length > 0 && args[0] == "--list") { foreach (var s in Sections) Console.WriteLine(s); return 0; }
        for (int i = 0; i < Sections.Length; i++)
        {
            if (args.Length > 0 && args[0] != Sections[i]) continue;
            Console.WriteLine("#begin " + Sections[i]);
            Bodies[i]();
            Console.WriteLine("#end " + Sections[i]);
        }
        return 0;
    }
}

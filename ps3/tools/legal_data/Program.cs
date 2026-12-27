// Writes ps3/game/legal_data.c from the tables of PKHeX.Core (github.com/kwsch/PKHeX, commit 3937423, GPLv3).
// PKHEX=<the folder of PKHeX> dotnet run -- <ps3/game/legal_data.c>
using System.Globalization;
using System.Reflection;
using System.Text;
using System.Text.RegularExpressions;
using PKHeX.Core;

const int Species = 386, Moves = 354, Languages = 8;
const BindingFlags Any = BindingFlags.Static | BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic;

var core = typeof(PKM).Assembly;
var text = new StringBuilder();
text.Append("// Made by ps3/tools/legal_data from PKHeX.Core (github.com/kwsch/PKHeX, commit 3937423, GPLv3).\n");
text.Append("#include \"legal_data.h\"\n");

Type Core(string name) => core.GetType("PKHeX.Core." + name) ?? throw new Exception(name);
object Field(string type, string name) => Core(type).GetField(name, Any)?.GetValue(null) ?? throw new Exception(name);
object Get(object o, string name)
{
    for (var t = o.GetType(); t != null; t = t.BaseType)
    {
        var p = t.GetProperty(name, Any | BindingFlags.DeclaredOnly);
        if (p != null)
            return p.GetValue(o);
        var f = t.GetField(name, Any | BindingFlags.DeclaredOnly);
        if (f != null)
            return f.GetValue(o);
    }
    return null;
}
int Num(object o, string name) => Get(o, name) is { } v ? Convert.ToInt32(v) : 0;

void Table(string head, IEnumerable<string> items)
{
    text.Append("\nconst ").Append(head).Append(" = {\n");
    var line = new StringBuilder("   ");
    foreach (var item in items)
    {
        if (line.Length + item.Length + 2 > 120)
        {
            text.Append(line).Append('\n');
            line.Clear().Append("   ");
        }
        line.Append(' ').Append(item).Append(',');
    }
    text.Append(line).Append("\n};\n");
}
void Numbers<T>(string head, IEnumerable<T> items) => Table(head, items.Select(x => Convert.ToInt64(x).ToString()));

// Texts, each one time.
var chars = new List<int> { 0 };
var places = new Dictionary<string, int> { [""] = 0 };
int Text(string s)
{
    if (!places.TryGetValue(s ?? "", out var at))
    {
        places[s] = at = chars.Count;
        chars.AddRange(s.Select(c => (int)c));
        chars.Add(0);
    }
    if (at > ushort.MaxValue)
        throw new Exception("too much text");
    return at;
}
var names = new List<int[]> { new int[Languages] };
int Names(string[] s)
{
    var row = new int[Languages];
    for (int i = 0; i < Languages && i < s.Length; i++)
        row[i] = Text(s[i]);
    var at = names.FindIndex(x => x.SequenceEqual(row));
    if (at < 0)
    {
        at = names.Count;
        names.Add(row);
    }
    return at;
}

// Species.
int[] Bits(bool[] flags)
{
    var r = new int[2];
    for (int i = 0; i < flags.Length && i < 64; i++)
        if (flags[i])
            r[i / 32] |= 1 << (i % 32);
    return r;
}
string Hex(int v) => v == 0 ? "0" : $"0x{(uint)v:X}";
Table($"LegalPersonal legal_personal[MAX_SPECIES + 1]", Enumerable.Range(0, Species + 1).Select(s =>
{
    var p = PersonalTable.RS[s];
    var h = PersonalTable.HGSS[s];
    var m = new[] { PersonalTable.RS[s], PersonalTable.E[s], PersonalTable.FR[s] }.Select(x => Bits(x.TMHM)).ToArray();
    var e = PersonalTable.E[s];
    if (e.Gender != p.Gender || e.EggGroup1 != p.EggGroup1 || e.EggGroup2 != p.EggGroup2)
        throw new Exception("the games differ");
    return $"{{ {{ {p.HP}, {p.ATK}, {p.DEF}, {p.SPE}, {p.SPA}, {p.SPD} }}, {p.Gender}, "
           + $"{EntityGender.GetGenderRatio((ushort)s)}, {p.EXPGrowth}, {h.EXPGrowth}, {p.HatchCycles}, {p.EggGroup1}, "
           + $"{p.EggGroup2}, {p.BaseFriendship}, {{ {p.Ability1}, {p.Ability2} }}, {{ "
           + string.Join(", ", m.Select(x => $"{{ {Hex(x[0])}, {Hex(x[1])} }}")) + $" }}, {Hex(Bits(e.TypeTutors)[0])} }}";
}));
var national = Enumerable.Range(0, 440).Select(i => (int)SpeciesConverter.GetNational3((ushort)i)).ToArray();
Numbers("u16 legal_national[]", national);
text.Append("const u16 legal_national_count = 440;\n");

// Moves.
ILearnSource[] sources = [LearnSource3RS.Instance, LearnSource3E.Instance, LearnSource3FR.Instance, LearnSource3LG.Instance];
var learn = new List<int>();
var learnAt = new List<string>();
foreach (var source in sources)
{
    var at = new List<int>();
    for (ushort s = 0; s <= Species; s++)
    {
        at.Add(learn.Count);
        var set = source.GetLearnset(s, 0);
        var levels = set.GetAllLevels();
        var moves = set.GetAllMoves();
        for (int i = 0; i < moves.Length; i++)
            learn.Add((levels[i] << 9) | moves[i]);
    }
    at.Add(learn.Count);
    learnAt.Add("{ " + string.Join(", ", at) + " }");
}
Table("u16 legal_learn_at[GAMES][MAX_SPECIES + 2]", learnAt);
Numbers("u16 legal_learn[]", learn);
var egg = new List<int>();
var eggAt = new List<int>();
for (ushort s = 0; s <= Species; s++)
{
    eggAt.Add(egg.Count);
    var all = sources.Select(x => ((IEggSource)x).GetEggMoves(s, 0).ToArray()).ToArray();
    if (all.Any(x => !x.SequenceEqual(all[0])))
        throw new Exception("egg moves differ");
    egg.AddRange(all[0].Select(x => (int)x));
}
eggAt.Add(egg.Count);
Numbers("u16 legal_egg_at[MAX_SPECIES + 2]", eggAt);
Numbers("u16 legal_egg[]", egg);
Numbers("u16 legal_machines[LEGAL_MACHINES]", PersonalInfo3.MachineMovesTechnical.ToArray().Concat(PersonalInfo3.MachineMovesHidden.ToArray()));
Numbers("u16 legal_tutors[LEGAL_TUTORS]", new[] {
    5, 14, 25, 34, 38, 68, 69, 102, 118, 135, 138, 86, 153, 157, 164, 223, 205, 244, 173, 196, 203, 189, 8, 207, 214, 129, 111,
    9, 7, 210 });
int[] xd = [(int)Move.SelfDestruct, (int)Move.SkyAttack, (int)Move.Nightmare];
Numbers("u8 legal_xd_tutors[MAX_SPECIES + 1]", Enumerable.Range(0, Species + 1).Select(s =>
    xd.Select((m, i) => LearnSource3RS.GetIsTutor((ushort)s, (ushort)m) ? 1 << i : 0).Sum()));
Numbers("u8 legal_move_pp[MAX_MOVE + 1]", Enumerable.Range(0, Moves + 1).Select(m =>
    MoveInfo.GetPP(EntityContext.Gen3, (ushort)m) | (MoveInfo.IsSketchValid((ushort)m, EntityContext.Gen3) ? 0 : 0x80)));

// Evolution.
var evolutions = new List<string>();
for (ushort s = 1; s <= Species; s++)
    foreach (var v in EvolutionTree.Evolves3.Forward.GetForward(s, 0).Span)
        evolutions.Add($"{{ {s}, {v.Species}, {v.Argument}, {(int)v.Method}, {v.Level}, {v.LevelUp} }}");
Table("LegalEvolution legal_evolutions[]", evolutions);
text.Append($"const u16 legal_evolution_count = {evolutions.Count};\n");

Table("u32 legal_exp[6][100]", Enumerable.Range(0, 6).Select(g =>
    "{ " + string.Join(", ", Enumerable.Range(1, 100).Select(l => Experience.GetEXP((byte)l, (byte)g))) + " }"));
Numbers("u8 legal_items[MAX_ITEM + 1]", Enumerable.Range(0, 377).Select(i =>
    ItemRestrictions.IsHeldItemAllowed(i, EntityContext.Gen3) ? 1 : 0));
Numbers("u8 legal_hatch[256]", Enumerable.Range(0, 256).Select(i =>
    (EggHatchLocation3.IsValidMet3RS((ushort)i) ? 1 : 0) | (EggHatchLocation3.IsValidMet3E((ushort)i) ? 2 : 0)
    | (EggHatchLocation3.IsValidMet3FRLG((ushort)i) ? 4 : 0)));

// Encounters.
var locks = new List<string>();
var teams = new List<string>();
var teamsAt = new Dictionary<string, int>();
(int, int) Teams(ReadOnlyMemory<TeamLock> prior)
{
    var rows = new List<string>();
    foreach (var team in prior.Span)
        rows.Add(string.Join(" ", team.Locks.Select(k => $"{{{Get(k, "Nature")},{Get(k, "Gender")},{Get(k, "Ratio")},{Get(k, "State")}}}")));
    var key = string.Join("|", rows);
    if (!teamsAt.TryGetValue(key, out var at))
    {
        teamsAt[key] = at = teams.Count;
        foreach (var row in rows)
        {
            var list = row.Split(' ', StringSplitOptions.RemoveEmptyEntries);
            teams.Add($"{{ {locks.Count}, {list.Length} }}");
            locks.AddRange(list);
        }
    }
    return (at, rows.Count);
}
int Bit(GameVersion v) => v is >= GameVersion.S and <= GameVersion.LG ? 1 << ((int)v - 1) : v == GameVersion.CXD ? 0x80 : 0;
int Versions(GameVersion v)
{
    var r = Bit(v);
    if (r == 0)
        foreach (var one in new[] { GameVersion.S, GameVersion.R, GameVersion.E, GameVersion.FR, GameVersion.LG, GameVersion.CXD })
            if (v.Contains(one))
                r |= Bit(one);
    return r;
}
string[] Strings(object memory) => memory is ReadOnlyMemory<string> m ? m.ToArray() : [];
var enc = new List<string>();
var sets = new List<int>();
void Set(params object[] parts)
{
    sets.Add(enc.Count);
    var seen = new HashSet<string>();
    foreach (var part in parts)
        foreach (var e in (System.Collections.IEnumerable)part)
        {
            if (e.GetType().GetProperty("Slots") != null)
            {
                foreach (var slot in (System.Collections.IEnumerable)Get(e, "Slots"))
                    One(slot, seen);
                continue;
            }
            One(e, seen);
        }
}
void One(object o, HashSet<string> seen)
{
    var e = (IEncounterTemplate)o;
    var kind = o switch
    {
        EncounterStatic3 => "ENC_STATIC", EncounterSlot3 => o.GetType().Name == "EncounterSlot3Swarm" ? "ENC_SWARM" : "ENC_SLOT",
        EncounterTrade3 => "ENC_TRADE", EncounterGift3 => "ENC_GIFT", EncounterGift3NY => "ENC_GIFT_NY",
        EncounterGift3JPN => "ENC_GIFT_JP", EncounterGift3Colo => "ENC_COLO_GIFT", EncounterShadow3Colo => "ENC_COLO_SHADOW",
        EncounterStarter3Colo => "ENC_COLO_STARTER", EncounterShadow3XD => "ENC_XD_SHADOW", EncounterStatic3XD => "ENC_XD_STATIC",
        EncounterTrade3XD => "ENC_XD_TRADE", EncounterSlot3XD => "ENC_XD_SLOT", _ => throw new Exception(o.GetType().Name),
    };
    var version = e.Version;
    var flags = (e.IsEgg ? 1 : 0) | (Get(o, "FatefulEncounter") is true ? 2 : 0) | (Get(o, "IsRoaming") is true ? 4 : 0)
                | (Get(o, "RibbonNational") is true ? 8 : 0);
    var moves = o is IMoveset { Moves: { HasMoves: true } x } ? new[] { x.Move1, x.Move2, x.Move3, x.Move4 } : new ushort[4];
    var game = 255;
    if (e.IsEgg && moves[0] == 0)
    {
        try { game = Array.IndexOf(sources, GameData.GetLearnSource(version)); }
        catch (ArgumentOutOfRangeException) { }
        Console.WriteLine($"egg {kind} {e.Species} {version}: {game}");
    }
    var trainer = 0;
    var nickname = 0;
    if (o is EncounterGift3 g3 && !string.IsNullOrWhiteSpace(g3.OriginalTrainerName))
        trainer = Names(Enumerable.Repeat(g3.OriginalTrainerName, Languages).ToArray());
    else if (o is EncounterGift3JPN)
        trainer = Names(["", "トウキョー", "ヨコハマ", "ナゴヤ", "オーサカ", "フクオカ", "サッポロ"]);
    else if (Get(o, "TrainerNames") is { } list)
        trainer = Names(Strings(list));
    if (Get(o, "Nicknames") is { } nick && Strings(nick).Length != 0)
        nickname = Names(Strings(nick));
    var team = Get(o, "PartyPrior") is ReadOnlyMemory<TeamLock> prior ? Teams(prior) : (0, 0);
    int[] iv = o is EncounterTrade3 t ? [t.IVs.HP, t.IVs.ATK, t.IVs.DEF, t.IVs.SPE, t.IVs.SPA, t.IVs.SPD] : new int[6];
    if (iv.Any(v => v is < 0 or > 31))
        throw new Exception("random IV in a trade");
    int[] contest = o is IContestStatsReadOnly c
        ? [c.ContestCool, c.ContestBeauty, c.ContestCute, c.ContestSmart, c.ContestTough, c.ContestSheen] : new int[6];
    var gift = o is EncounterGift3;
    var tid = Num(o, "TID16");
    var sid = Num(o, "SID16");
    var shiny = e.Shiny switch { Shiny.Random => 0, Shiny.Never => 1, Shiny.Always => 2, Shiny.FixedValue => 3, _ => throw new Exception() };
    var gender = o is IFixedGender { Gender: var one } ? one : 0;
    var otGender = o is EncounterTrade3 t3 ? t3.OTGender : Num(o, "OriginalTrainerGender");
    var ability = o is EncounterTrade3 t4 ? (t4.Ability == AbilityPermission.OnlyFirst ? 1 : 2) : 0;
    var row = $"{{ {kind}, {Versions(version)}, {e.Form}, {e.LevelMin}, {e.LevelMax}, {((ILocation)o).Location}, {(int)e.FixedBall}, "
              + $"{shiny}, {flags}, {(gift ? ((EncounterGift3)o).MetLevel : 0)}, {(gift ? (int)((EncounterGift3)o).Method : 0)}, "
              + $"{(gift ? Num(o, "Language") : 0)}, {otGender}, {gender}, {(o is EncounterSlot3XD ? Num(o, "SlotNumber") : 0)}, "
              + $"{ability}, {Num(o, "Distribution")}, {game}, {e.Species}, {{ {string.Join(", ", moves)} }}, {tid}, {sid}, {trainer}, "
              + $"{nickname}, {team.Item1}, {team.Item2}, {(o is EncounterTrade3 t5 ? t5.PID : 0)}u, {{ {string.Join(", ", iv)} }}, "
              + $"{{ {string.Join(", ", contest)} }} }}";
    if (seen.Add(row))
        enc.Add(row);
}
object Rse(string n) => Field("Encounters3RSE", n);
object Frlg(string n) => Field("Encounters3FRLG", n);
object Colo(string n) => Field("Encounters3Colo", n);
object Xd(string n) => Field("Encounters3XD", n);
Set(Rse("ColoGiftsR"));
Set(Rse("ColoGiftsS"));
Set(Field("EncountersWC3", "Encounter_WC3"));
Set(Field("EncountersWC3", "PCNY"));
Set(Field("EncountersWC3", "PCJP"));
Set(Rse("TradeGift_RS"));
Set(Rse("TradeGift_E"));
Set(Frlg("TradeGift_FR"));
Set(Frlg("TradeGift_LG"));
Set(Frlg("TradeGift_FRLG"));
Set(Rse("StaticR"));
Set(Rse("StaticS"));
Set(Rse("StaticE"));
Set(Rse("StaticRSE"));
Set(Frlg("StaticFR"));
Set(Frlg("StaticLG"));
Set(Frlg("StaticFRLG"));
Set(Rse("SlotsSwarmRSE"));
Set(Rse("SlotsR"));
Set(Rse("SlotsS"));
Set(Rse("SlotsE"));
Set(Frlg("SlotsFR"));
Set(Frlg("SlotsLG"));
Set(Xd("Trades"));
Set(Colo("Shadow"));
Set(Colo("Starters"));
Set(Colo("Gifts"));
Set(Xd("Shadow"));
Set(Xd("Gifts"));
Set(Colo("EReader"));
Set(Xd("Slots"));
sets.Add(enc.Count);
Table("Enc legal_encounters[]", enc);
Numbers("u16 legal_sets[SETS + 1]", sets);
Table("LegalTeam legal_teams[]", teams);
Table("LegalLock legal_locks[]", locks);

// Names of species: as the games of Generation 3 write them, and as PKHeX lists them.
int[] langs = [1, 2, 3, 4, 5, 7];
string Rows(Func<ushort, int, string> f) => string.Join(",\n    ", Enumerable.Range(0, Languages).Select(l =>
    "{ " + string.Join(", ", Enumerable.Range(0, Species + 1).Select(s => langs.Contains(l) ? Text(f((ushort)s, l)) : 0)) + " }"));
var gameNames = Rows((s, l) => SpeciesName.GetSpeciesNameGeneration(s, l, 3));
var listNames = Rows((s, l) => s == 0 ? "" : SpeciesName.GetSpeciesName(s, l));
text.Append($"\nconst u16 legal_species_names[LEGAL_LANGUAGES][MAX_SPECIES + 1] = {{\n    {gameNames}\n}};\n");
text.Append($"\nconst u16 legal_species_list[LEGAL_LANGUAGES][MAX_SPECIES + 1] = {{\n    {listNames}\n}};\n");

// Characters.
string Hexes(IEnumerable<int> c) => "{ " + string.Join(", ", c.Select(Hex)) + " }";
var gba = new[] { 2, 1 }.Select(l => Enumerable.Range(0, 256).Select(i =>
{
    Span<char> r = stackalloc char[1];
    return StringConverter3.LoadString([(byte)i], r, l) == 0 ? 0 : (int)r[0];
}));
Table("u16 legal_chars[2][256]", gba.Select(Hexes));
var gc = new[] { 2, 1 }.Select(l => Enumerable.Range(0, 256).Select(i =>
{
    Span<byte> r = stackalloc byte[2];
    StringConverter3GC.RemapGlyphs3GC([(byte)i], GCRegion.NTSC_U, l, r);
    return (r[0] << 8) | r[1];
}));
Table("u16 legal_chars_gc[2][256]", gc.Select(Hexes));

// The word filters: each pattern without its choices. A header (bit 0: at the start, bit 1: at the end, then the length),
// then the characters; 0xFFFF: any character except the next one.
IEnumerable<string> Expand(string p)
{
    var m = Regex.Match(p, @"\(([^()]*)\)");
    if (m.Success)
        return m.Groups[1].Value.Split('|').SelectMany(x => Expand(p[..m.Index] + x + p[(m.Index + m.Length)..]));
    m = Regex.Match(p, @"\[([^\]^][^\]]*)\]");
    if (m.Success)
        return m.Groups[1].Value.SelectMany(x => Expand(p[..m.Index] + (x is '.' or '$' ? "\\" : "") + x + p[(m.Index + m.Length)..]));
    m = Regex.Match(p, @"(\\?.)\?");
    if (m.Success)
        return Expand(p[..m.Index] + m.Groups[1].Value + p[(m.Index + m.Length)..]).Concat(Expand(p[..m.Index] + p[(m.Index + m.Length)..]));
    return [p];
}
var words = new List<int>();
foreach (var file in new[] { "badwords_switch", "badwords_3ds" })
{
    var seen = new HashSet<string>();
    foreach (var line in Util.GetStringResource(file).ToLowerInvariant().Split('\n'))
        foreach (var one in Expand(line.TrimEnd('\r')))
        {
            var p = one;
            var head = p.StartsWith('^') ? 1 : 0;
            p = head != 0 ? p[1..] : p.StartsWith(".*") ? p[2..] : p;
            if (p.EndsWith('$') && !p.EndsWith("\\$"))
            {
                head |= 2;
                p = p[..^1];
            }
            else if (p.EndsWith(".*"))
                p = p[..^2];
            p = Regex.Replace(p, @"\[\^(.)\]", "\uFFFF$1").Replace("\\", "");
            if (one.Contains("[^") ? p.Any(c => "^*+?|()[]{}".Contains(c)) : p.Any(c => "^*+?|()[]{}".Contains(c)))
                throw new Exception("pattern: " + line);
            if (!seen.Add(head + p))
                continue;
            words.Add(head | (p.Length << 2));
            words.AddRange(p.Select(c => (int)c));
        }
    words.Add(0xFFFF);
}
Table("u16 legal_words[]", words.Select(w => w < 128 ? w.ToString() : Hex(w)));

// Names of Pokemon that a filter would hit, and which list does not count for them (1: Switch, 2: 3DS).
var free = new SortedDictionary<string, int>(StringComparer.Ordinal);
bool Hits(string type, string s)
{
    var regexes = (Regex[])Field(type, "Regexes");
    Span<char> clean = stackalloc char[s.Length];
    var n = TextNormalizer.Normalize(s, clean);
    var c = clean[..n].ToString();
    return regexes.Any(r => r.IsMatch(c));
}
foreach (var l in new[] { 1, 2, 3, 4, 5, 7, 8, 9, 10 })
    for (ushort s = 1; s <= 807; s++)
    {
        var name = SpeciesName.GetSpeciesName(s, l).ToLowerInvariant();
        var mask = (s <= Species && langs.Contains(l) && Hits("WordFilterNX", name) ? 1 : 0) | (Hits("WordFilter3DS", name) ? 2 : 0);
        if (mask != 0)
            free[name] = free.GetValueOrDefault(name) | mask;
    }
Table("LegalFree legal_free[]", free.Select(x => $"{{ {Text(x.Key)}, {x.Value} }}"));
text.Append($"const u16 legal_free_count = {free.Count};\n");

// The names that the games of Hoenn suggest for the player leave other characters after the end.
var patterns = new List<string>();
var source3 = File.ReadAllText(Path.Combine(Environment.GetEnvironmentVariable("PKHEX"), "PKHeX.Core/PKM/Strings/Trash/TrashTrainer3.cs"));
var game3 = 0;
var lang3 = 0;
foreach (var line in source3.Split('\n'))
{
    var m = Regex.Match(line, @"bool IsPatternDefault([RSE])\(");
    if (m.Success)
        game3 = m.Groups[1].Value switch { "S" => 1, "R" => 2, _ => 3 };
    m = Regex.Match(line, @"^\s*(English|French|Italian|German|Spanish) => trash");
    if (m.Success)
        lang3 = (int)Enum.Parse<LanguageID>(m.Groups[1].Value);
    m = Regex.Match(line, @"\[((?:0x[0-9A-F]{2}(?:, )?){7})\] => gender == ([01])");
    if (m.Success)
        patterns.Add($"{{ {game3}, {lang3}, {m.Groups[2].Value}, {{ {m.Groups[1].Value} }} }}");
}
Table("LegalTrash legal_trash[]", patterns);
text.Append($"const u16 legal_trash_count = {patterns.Count};\n");

Table("u16 legal_names[][LEGAL_LANGUAGES]", names.Select(x => "{ " + string.Join(", ", x) + " }"));
Table("u16 legal_text[]", chars.Select(c => c < 128 ? c.ToString() : Hex(c)));
File.WriteAllText(args[0], text.ToString());
Console.WriteLine($"{enc.Count} encounters, {names.Count} names, {chars.Count} characters, {words.Count} of words, {free.Count} free, {patterns.Count} patterns");

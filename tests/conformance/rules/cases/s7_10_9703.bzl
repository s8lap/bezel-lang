//! case: s7_10_9703
//! doc: spec
//! section: 7.10
//! title: a generic class's `Dictionary<string, T?>` field at bool stores both a value and null
//! rule: `T?` always means "the nullable form of T," regardless of constraint.
//! cites: 7.10, 14.1
//! expect: run
//! output: False
//!   111114
//! notes: Harvested from rev-m120 (p_bool; the generic nullable-value-slot matrix). The source ran 200x
//!   for a leak hunt the corpus runner does not decide; one pass is kept. same at bool: a stored
//!   false is a PRESENT value, so `ds["k"] <> null` still adds 100.
module Conf;
// trace: ds is Dictionary<string, bool?> (the field's `T?` is the nullable form of T = bool, §7.10). Constructor: ds["k"] := true (non-null), ds["n"] := null (a nullable value slot admits null). Overwrite replaces k with false, so Get() = False and the first line is its rendering. Score: TryAdd("z") on an absent key is true (+1); the second TryAdd on the present key is false, so `not` is true (+10); ds["k"] <> null (+100); ds["n"] = null (+1000); TryGetValue("k") is true with a non-null r (+10000); TryGetValue("n") is true (the key is present) and r is null (+100000); ds.Count is 3 (k, n, z). 1 + 10 + 100 + 1000 + 10000 + 100000 + 3 = 111114.
public class HD<T>
  public owned ds: Dictionary<string, T?>;
  public constructor(v: T)
    ds := new Dictionary<string, T?>();
    ds["k"] := v;
    ds["n"] := null;
  end constructor;
  public method Overwrite(v: T)
    ds["k"] := v;
  end Overwrite;
  public method Get(): T? return ds["k"]; end Get;
  public method Score(w: T): int
    var n := 0;
    if ds.TryAdd("z", w) then n := n + 1; end if;
    if not ds.TryAdd("z", w) then n := n + 10; end if;
    if ds["k"] <> null then n := n + 100; end if;
    if ds["n"] = null then n := n + 1000; end if;
    var r: T?;
    if ds.TryGetValue("k", out r) then
      if r <> null then n := n + 10000; end if;
    end if;
    if ds.TryGetValue("n", out r) then
      if r = null then n := n + 100000; end if;
    end if;
    return n + ds.Count;
  end Score;
end HD;
public class Program
  public static method Main(): int
    using var h := new HD<bool>(true);
    h.Overwrite(false);
    Console.WriteLine($"{h.Get()!}");
    Console.WriteLine(h.Score(true));
    return 0;
  end Main;
end Program;

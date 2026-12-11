//! case: s7_10_9708
//! doc: spec
//! section: 7.10
//! title: a generic class's `Dictionary<string, T?>` field at a nullable `int?` stores both a value and
//!   null
//! rule: When an unconstrained `T` is instantiated with a nullable type `U?`, the substituted `T?`
//!   denotes `U?` itself
//! cites: 7.10, 14.1
//! expect: run
//! output: 7
//!   111114
//! notes: Harvested from rev-m120 (r_ib; the generic nullable-value-slot matrix). The source ran 200x for
//!   a leak hunt the corpus runner does not decide; one pass is kept. T = int?, so the field is
//!   `Dictionary<string, int?>` by idempotence, not `int??`; a two-level optional would make `ds["n"]
//!   := null` or the null tests ill-typed.
module Conf;
// trace: T = int?. Substituting a nullable U? for T, `T?` denotes `int?` itself (§7.10), so ds is Dictionary<string, int?>; the constructor stores 5 and null; Overwrite stores 7, so Get() renders 7. Score: TryAdd z true (+1), second TryAdd false (+10), ds["k"] <> null (+100), ds["n"] = null (+1000), TryGetValue k true non-null (+10000), TryGetValue n true null (+100000), Count 3: 111114.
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
    using var h := new HD<int?>(5);
    h.Overwrite(7);
    Console.WriteLine($"{h.Get()!}");
    Console.WriteLine(h.Score(9));
    return 0;
  end Main;
end Program;

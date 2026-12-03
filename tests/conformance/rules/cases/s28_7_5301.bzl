//! case: s28_7_5301
//! doc: spec
//! section: 28.7
//! title: a DrainedEntry overwritten by a new entry disposes the displaced value first
//! rule: Assignment to an owned field or owned local disposes the displaced value
//! cites: 28.9
//! expect: run
//! output: disp 1
//!   k2
//!   disp 2
//! issue: 10122
//! notes: Spec 28.7: the right-hand side is evaluated, then the previous live value
//!   is disposed, then the new one stored. So `disp 1` precedes `k2`, and the
//!   explicit Dispose prints `disp 2`. stdlib 4.9: DrainedEntry.Value is
//!   `owned`. Leak on the pre-fix base, clean on the tip.
module M;
public class R
  public V: int;
  public constructor(v: int) V := v; end constructor;
  destructor Console.WriteLine($"disp {V}"); end destructor;
end R;
public class C
  public static method Main(): int
    var e := new DrainedEntry<string, R>($"k{1}", new R(1));
    e := new DrainedEntry<string, R>($"k{2}", new R(2));
    Console.WriteLine(e.Key);
    e.Dispose();
    return 0;
  end Main;
end C;

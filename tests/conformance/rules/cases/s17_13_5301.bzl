//! case: s17_13_5301
//! doc: spec
//! section: 17.13
//! title: a discarded DrainedEntry has its owned value disposed at the end of the discard statement
//! rule: An owned result is disposed at the end of the discard statement.
//! cites: 28.3.11
//! expect: run
//! output: disp 1
//! issue: 10122
//! notes: `_ := new DrainedEntry<string, R>(...)` discharges the disposal obligation
//!   when the statement completes: the destructor prints once. Leak on the
//!   pre-fix base.
module M;
public class R
  public V: int;
  public constructor(v: int) V := v; end constructor;
  destructor Console.WriteLine($"disp {V}"); end destructor;
end R;
public class C
  public static method Main(): int
    _ := new DrainedEntry<string, R>($"k{1}", new R(1));
    return 0;
  end Main;
end C;

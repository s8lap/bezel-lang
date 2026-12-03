//! case: s28_3_11_5301
//! doc: spec
//! section: 28.3.11
//! title: an unbound DrainedEntry temporary disposes its owned value after the key is read
//! rule: Such a temporary is disposed at the end of the full expression in which it
//!   is produced, after every use of it within that expression has completed
//! cites: 28.9
//! expect: run
//! output: k1
//!   disp 1
//! issue: 10122
//! notes: The temporary is disposed at the end of the full expression, after the
//!   member access `.Key` printed `k1`; the destructor prints once. Leak on the
//!   pre-fix base.
module M;
public class R
  public V: int;
  public constructor(v: int) V := v; end constructor;
  destructor Console.WriteLine($"disp {V}"); end destructor;
end R;
public class C
  public static method Main(): int
    Console.WriteLine(new DrainedEntry<string, R>($"k{1}", new R(1)).Key);
    return 0;
  end Main;
end C;

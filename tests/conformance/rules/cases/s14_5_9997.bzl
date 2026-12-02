//! case: s14_5_9997
//! doc: spec
//! section: 14.5
//! title: a lambda return that disagrees with a type parameter already bound by an argument is rejected
//! rule: All bindings a type parameter receives — across arguments, lambda returns, and the target — must be the **same type**.
//! cites: 14.5
//! expect: reject
//! diagnostic: same type
//! issue: 10074
//! notes: Harvested from the rev-c47 (#10074) review (probe g_reject_conflict). Spec-decided; verdict traced from 14.5 v0.361, not from a compiler run. Distinct from s14_5_9991: here R is bound by a plain argument r, and the Agreement sentence decides.
module Conf;
// trace: r := 1 binds R := int; the lambda returns the string "no", a second binding R := string; the two bindings are not the same type, so inference fails.
extension string
  public method Ext<T, R>(x: T, r: R, f: (T) -> R): R
    return f(x);
  end Ext;
end;

public class Program
  public static method Main()
    Console.WriteLine("k".Ext(3, 1, lambda(v) => "no").ToString());
  end Main;
end Program;

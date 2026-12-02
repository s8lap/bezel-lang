//! case: s14_5_9942
//! doc: spec
//! section: 14.5
//! title: an explicit argument violating the callee's bound is refused through ?.
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above
//! cites: 14.5, 14.2
//! expect: reject
//! diagnostic: constraint
//! issue: 10114
//! notes: Harvested from the rev-m69 (#10114) review (probe c3_nc_bound_violation_reject)
module Conf;
// trace: the explicit list binds U := R. R is a record that declares no IComparable<R> conformance, so the bound U: IComparable<U> is not satisfied at the call (14.2). Refused.
public record R
  public x: int;
end R;
public class Prog
  public method Bnd<U>(arr: Array<U>, f: (Array<U>) -> int): int where U: IComparable<U>
    return f(arr);
  end Bnd;
end Prog;
public class Program
  public static method Main(): int
    var a := new Array<R>();
    var b: Prog? := new Prog();
    var t: int? := b?.Bnd<R>(a, lambda(y) => y.Count);
    Console.WriteLine($"<{t}>");
    return 0;
  end Main;
end Program;

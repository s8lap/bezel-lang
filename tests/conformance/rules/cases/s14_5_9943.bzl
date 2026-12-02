//! case: s14_5_9943
//! doc: spec
//! section: 14.5
//! title: an explicit argument violating the callee's bound is refused by bare name
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above
//! cites: 14.5, 14.2
//! expect: reject
//! diagnostic: constraint
//! issue: 10114
//! notes: Harvested from the rev-m69 (#10114) review (probe c4_ident_bound_violation_reject)
module Conf;
// trace: as the ?. twin: U := R does not conform to IComparable<R>; refused at the call.
public record R
  public x: int;
end R;
public class Program
  public static method Bnd<U>(arr: Array<U>, f: (Array<U>) -> int): int where U: IComparable<U>
    return f(arr);
  end Bnd;
  public static method Main(): int
    var a := new Array<R>();
    var t: int := Bnd<R>(a, lambda(y) => y.Count);
    Console.WriteLine($"<{t}>");
    return 0;
  end Main;
end Program;

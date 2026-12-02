//! case: s14_5_9940
//! doc: spec
//! section: 14.5
//! title: an explicit list of two arguments at a one-parameter generic method through ?. is refused
//! rule: A shorter or a longer list is a compile error; there are no partial lists.
//! cites: 14.5, A.7
//! expect: reject
//! diagnostic: type argument
//! issue: 10114
//! notes: Harvested from the rev-m69 (#10114) review (probe c1_nc_wrong_arity_reject)
module Conf;
// trace: Apply declares one type parameter; the list supplies two. 14.5: a longer list is a compile error. The ?. spelling shares the GenericArgs slot (A.7). Refused.
public class Box
  public method Apply<U>(arr: Array<U>, f: (Array<U>) -> int): int
    return f(arr);
  end Apply;
end Box;
public class Program
  public static method Main(): int
    var a := new Array<int>();
    a.Add(1);
    var b: Box? := new Box();
    var t: int? := b?.Apply<int, int>(a, lambda(y) => y.Count);
    Console.WriteLine($"<{t}>");
    return 0;
  end Main;
end Program;

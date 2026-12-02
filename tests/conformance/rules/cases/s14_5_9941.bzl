//! case: s14_5_9941
//! doc: spec
//! section: 14.5
//! title: an explicit list of two arguments at a one-parameter generic method by bare name is refused
//! rule: A shorter or a longer list is a compile error; there are no partial lists.
//! cites: 14.5, A.7
//! expect: reject
//! diagnostic: type argument
//! issue: 10114
//! notes: Harvested from the rev-m69 (#10114) review (probe c2_ident_wrong_arity_reject)
module Conf;
// trace: Free declares one type parameter; the list supplies two: a longer list, a compile error (14.5).
public class Program
  public static method Free<U>(arr: Array<U>, f: (Array<U>) -> int): int
    return f(arr);
  end Free;
  public static method Main(): int
    var a := new Array<int>();
    a.Add(1);
    var t: int := Free<int, string>(a, lambda(y) => y.Count);
    Console.WriteLine($"<{t}>");
    return 0;
  end Main;
end Program;

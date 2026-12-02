//! case: s14_5_9944
//! doc: spec
//! section: 14.5
//! title: an explicit one-argument list at a one-parameter generic method by bare name binds it
//! rule: must supply exactly as many arguments as the method declares type parameters
//! cites: 14.5, A.7
//! expect: run
//! stdout: <3>
//! issue: 10114
//! notes: Harvested from the rev-m69 (#10114) review (probe c5_ident_list_binds_accept_prints_3)
module Conf;
// trace: U := int binds Array<int>; the lambda returns the Count 3; prints <3>.
public class Program
  public static method Free<U>(arr: Array<U>, f: (Array<U>) -> int): int
    return f(arr);
  end Free;
  public static method Main(): int
    var a := new Array<int>();
    a.Add(1);
    a.Add(2);
    a.Add(3);
    var t: int := Free<int>(a, lambda(y) => y.Count);
    Console.WriteLine($"<{t}>");
    return 0;
  end Main;
end Program;

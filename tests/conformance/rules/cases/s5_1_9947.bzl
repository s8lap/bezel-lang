//! case: s5_1_9947
//! doc: spec
//! section: 5.1
//! title: a T-typed element at an Array<T> target is admitted by identity
//! rule: every type converts to itself
//! cites: 5.1, 15.4
//! expect: run
//! stdout: 3
//! issue: 10110
//! notes: Harvested from the rev-m68 (#10110) review (probe s15_4_rev_m68_T_elements_admit; ruling control)
module Conf;
// trace: each element x has type T and the element target is T: identity (5.1), at every position including collection-literal elements (15.4). Make<int>(7) is an Array<int> of 3 elements; prints 3.
public class M
  public static method Make<T>(x: T): owned Array<T> => [x, x, x];
  public static method Main(): int
    Console.WriteLine($"{Make<int>(7).Count}");
    return 0;
  end Main;
end M;

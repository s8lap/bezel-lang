//! case: s14_2_9990
//! doc: spec
//! section: 14.2
//! title: a built-in generic type argument at a user-interface bound is rejected at an explicit call
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above.
//! cites: 14.2
//! expect: reject
//! diagnostic: constraint
//! issue: 10125
//! notes: Harvested from rev-m76 (c1). Admitting twin: s14_2_9992 (a type parameter that satisfies the bound).
module Conf;
// trace: Array<int> is a class listing IList<int> and its extensions only; no rule of the conformance list makes it conform to the user interface IUser, so G<Array<int>> violates `where T: IUser` and the call is the single error.
public interface IUser
  method Id(): int;
end IUser;
public class Util
  public method G<T>(): int where T: IUser
    return 0;
  end G;
end Util;
public class Program
  public static method Main(): int
    using var u := new Util();
    return u.G<Array<int>>();
  end Main;
end Program;

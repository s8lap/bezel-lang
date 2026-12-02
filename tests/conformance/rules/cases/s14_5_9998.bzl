//! case: s14_5_9998
//! doc: spec
//! section: 14.5
//! title: an inferred built-in generic argument is checked against a user bound after inference
//! rule: constraint satisfaction is checked after inference completes, on the full substitution, exactly as for a written type-argument list
//! cites: 14.5, 14.2
//! expect: reject
//! diagnostic: constraint
//! issue: 10125
//! notes: Harvested from rev-m76 (c2).
module Conf;
// trace: F(d) infers T := Dictionary<int,int>; the where clause is then read on the full substitution as for a written list; Dictionary<int,int> conforms to no user interface (14.2), so the call is an error.
public interface IUser
  method Id(): int;
end IUser;
public class Util
  public method F<T>(x: T): int where T: IUser
    return 0;
  end F;
end Util;
public class Program
  public static method Main(): int
    using var u := new Util();
    using var d := new Dictionary<int, int>();
    return u.F(d);
  end Main;
end Program;

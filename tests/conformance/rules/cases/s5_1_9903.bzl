//! case: s5_1_9903
//! doc: spec
//! section: 5.1
//! title: a type parameter converts to the user interface its constraint names
//! rule: a type parameter to an interface or class its constraints guarantee
//! cites: 5.1, 14.2
//! expect: accept
//! issue: 10131
//! notes: Harvested from rev-c50 (#10131) (h14). 
module Conf;
// trace: T: IUser, so T's constraints guarantee conformance to IUser (§14.2 rule 6); §5.1 admits a type parameter to an interface its constraints guarantee. F binds the borrowed t to an IUser local and calls Id.

public interface IUser
  method Id(): int;
end IUser;

public class C
  public static method F<T>(t: T): int where T: IUser
    var u: IUser := t;
    return u.Id();
  end F;
end C;

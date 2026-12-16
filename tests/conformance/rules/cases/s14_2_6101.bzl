//! case: s14_2_6101
//! doc: spec
//! section: 14.2
//! title: a class inheriting the matching public member from a base class conforms
//! rule: Implementation may be direct (the class declares the matching members), inherited (a
//!   base class declares them)
//! cites: 11.2, 14.2
//! expect: accept
//! notes: Admitting twin for #10717 (inherited).
module Conf;
public class Base
  public method ToString(format: string): string => "x";
end Base;
public class C: Base, IFormattable
end C;
public class Repo<T> where T: IFormattable
end Repo;
public class Use
  private _r: Repo<C>?;
end Use;

//! case: s11_2_6101
//! doc: spec
//! section: 11.2
//! title: a private member does not discharge the built-in interface obligation
//! rule: A member **matches** an interface member when it is declared `public`
//! cites: 11.2, 14.2
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! notes: Pins #10717; admitting twins: public-member, inherited-member and record cases.
module Conf;
public class C: IFormattable
  private method ToString(format: string): string => "x";
end C;
public class Repo<T> where T: IFormattable
end Repo;
public class Use
  private _r: Repo<C>?;
end Use;

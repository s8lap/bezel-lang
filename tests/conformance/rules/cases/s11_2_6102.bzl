//! case: s11_2_6102
//! doc: spec
//! section: 11.2
//! title: a public member discharges the built-in interface obligation
//! rule: A member **matches** an interface member when it is declared `public`
//! cites: 11.2, 14.2
//! expect: accept
//! notes: Admitting twin for #10717.
module Conf;
public class C: IFormattable
  public method ToString(format: string): string => "x";
end C;
public class Repo<T> where T: IFormattable
end Repo;
public class Use
  private _r: Repo<C>?;
end Use;

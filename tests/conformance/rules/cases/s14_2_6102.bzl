//! case: s14_2_6102
//! doc: spec
//! section: 14.2
//! title: a record listing IFormattable and declaring the member public conforms
//! rule: **T is a record** that lists I (or any interface extending I) in its inheritance clause
//!   and declares matching members
//! cites: 11.2, 14.2
//! expect: accept
//! notes: Admitting twin for #10717 (record).
module Conf;
public record R: IFormattable
  public method ToString(format: string): string => "x";
end R;
public class Repo<T> where T: IFormattable
end Repo;
public class Use
  private _r: Repo<R>?;
end Use;

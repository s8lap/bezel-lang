//! case: s17_11_0076
//! doc: spec
//! section: 17.11
//! title: default(T) is the zero-value remedy for a body-only record
//! rule: The types for which `default(T)` is defined are exactly the defaultable
//!   types
//!   ... Records all of whose declared fields are defaultable and which are not
//!   constructor-only ([§9.9](#sec-constructor-only-records)): the record value
//!   with each field at its zero value. For positional records, the positional
//!   fields are considered. For body-only records, the backing storage of all
//!   auto-properties is considered.
//! cites: 17.11, 9.2
//! expect: run
//! stdout: 0
//! issue: 10232
//! notes: Harvested from the #10232 review (r44-n06-sema-record's
//!   r44_n06_10232_twin_record_default_operator). The remedy the rejection's
//!   own diagnostic names: a body-only record with no declared constructor is
//!   defaultable, so `default(BoxD)` still yields the zero value.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The record declares one auto-property of a defaultable type (`int`)
// and is not constructor-only, so §17.11 makes it defaultable and
// `default(BoxD)` yields the record value with each field at its zero value.

public record BoxD
  public property Value: int;
end BoxD;

public class Program
  public static method Main()
    var b := default(BoxD);
    Console.WriteLine(b.Value);
  end Main;
end Program;

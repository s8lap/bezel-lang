//! case: l5_6001
//! doc: stdlib
//! section: 5
//! title: a Where predicate that is a bool-returning method reference is admitted and filters
//! rule: public method Where(predicate: (T) -> bool): IEnumerable<T>;
//! cites: 5, 27.1.1, 27.6
//! expect: run
//! stdout: 0
//! notes: Harvested from the #9862 review (rev-m03, reviewer probe m3_9862_methodref, the repaired form of the
//!   producer's l5_10583, which called the removed String.IsNullOrEmpty). The formed value's return slot is
//!   judged as a value's slot under 27.1.1.
module Conf;
// trace: string.IsNullOrWhiteSpace forms (string?) -> bool, assignable to Where's (string) -> bool. Neither "ab" nor
// "cde" is null, empty or whitespace, so the predicate is false for both and Count() is 0.

public class Program
  public static method Main()
    using var names: Array<string> := ["ab", "cde"];
    using var q := names.Where(string.IsNullOrWhiteSpace);
    Console.WriteLine(q.Count());
  end Main;
end Program;

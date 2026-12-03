//! case: s15_4_5304
//! doc: spec
//! section: 15.4
//! title: a parenthesized collection literal as an indexer base has no determinable target type
//! rule: A collection literal in a position where no target type is determinable is
//!   a compile error
//! cites: 15.1
//! expect: reject
//! diagnostic: no determinable target type
//! issue: 10213
//! notes: The indexer base position supplies no target type. Rejected on the tip;
//!   the annotated twin below is admitted.
module M;
public class C
  public static method Main()
    Console.WriteLine(([1, 2])[0].ToString());
  end Main;
end C;

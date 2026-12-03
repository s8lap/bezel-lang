//! case: s15_4_5305
//! doc: spec
//! section: 15.4
//! title: an empty collection literal as an indexer base has no determinable target type
//! rule: A collection literal in a position where no target type is determinable is
//!   a compile error
//! cites: 15.1
//! expect: reject
//! diagnostic: no determinable target type
//! issue: 10213
//! notes: Same rule at an empty literal base.
module M;
public class C
  public static method Main()
    Console.WriteLine([][0].ToString());
  end Main;
end C;

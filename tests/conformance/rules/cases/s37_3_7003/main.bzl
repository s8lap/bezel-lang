//! case: s37_3_7003
//! doc: spec
//! section: 37.3
//! title: disposing an IMPORTED indexer read is rejected
//! rule: A getter is a borrow-producing position — properties and indexers do not
//!   carry `owned` ... so its return is always a borrow ... `Dispose()` or a direct
//!   `DisposeAsync()` call through a borrow is a compile error.
//! cites: 37.3, 36.4, 2.8.2
//! expect: reject
//! diagnostic: getter result
//! issue: 11437
//! notes: Harvested from the #11437 review's corpus-candidates
//!   (s37_3_11437_indexer_read_not_disposed's refused twin, at the imported
//!   spelling). An imported class has the rules of a local one, so the
//!   indexer read in the other module lends at every type and the disposal
//!   through that borrow is the rule's refusal. The accepting twin is the
//!   same imported indexer read, awaited (the same file with `await b[0];` in
//!   place of `b[0].Dispose();`); s37_3_7004 is the twin of s37_3_7001, not of
//!   this case.
module Conf;
import System;
import Lib;
public class Program
  public static method Main(): int
    using var b := new Bx();
    b[0].Dispose();
    return 0;
  end Main;
end Program;

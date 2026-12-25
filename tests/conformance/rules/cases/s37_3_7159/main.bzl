//! case: s37_3_7159
//! doc: spec
//! section: 37.3
//! title: an IMPORTED indexer read is a borrow, and awaiting it is admitted
//! rule: A getter is a borrow-producing position — properties and indexers do not carry
//!   `owned` ... so its return is always a borrow
//! cites: 37.3, 36.4, 30.5, 2.8.2
//! expect: run
//! stdout: end
//! issue: 11437
//! notes: Harvested from the #11437 review's corpus-candidates (t_7003), the
//!   accepting twin of the imported disposal row s37_3_7003. An imported
//!   class has the rules of a local one, so the indexer read in the other
//!   module lends at every type and its return is always a borrow; a borrow
//!   is not a disposal, so the await is admitted and the program prints
//!   "end". The corpus's own row for the local spelling is s37_3_7004.
module Conf;
import System;
import System.Threading.Tasks;
import Lib;

public class Program
  public static async method Main(): Task<int>
    using var b := new Bx();
    await b[0];
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;

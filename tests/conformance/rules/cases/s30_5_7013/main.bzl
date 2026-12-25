//! case: s30_5_7013
//! doc: spec
//! section: 30.5
//! title: an IMPORTED `OwningTask<T>` awaited as a bare statement is rejected
//! rule: For a `OwningTask<T>` not awaited in an owned-consuming context — a bare
//!   expression-statement `await t;`, whose minted result would be dropped silently,
//!   or an await in a non-owned-consuming expression position (a non-`owned` argument,
//!   an operand of a larger expression) — the await is a compile error.
//! cites: 30.5, 2.8.2
//! expect: reject
//! diagnostic: owned-consuming
//! issue: 11443
//! notes: Harvested from the #11443 review's corpus-candidates
//!   (s30_5_11443_imported_owning_task_bare_await_leaks). An imported class has
//!   the rules of a local one, so the Pattern B await at the imported spelling
//!   must appear in an owned-consuming context like the local one; a bare
//!   expression statement is not one, and the minted result would be dropped.
module Conf;
import Lib;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Program
  public static async method Main(): Task<int>
    using var b := new Bx();
    await b.Value;
    return 0;
  end Main;
end Program;

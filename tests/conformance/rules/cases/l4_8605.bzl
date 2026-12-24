//! case: l4_8605
//! doc: stdlib
//! section: 4
//! title: a borrowing map over sendable-value key and value categories is sendable
//! rule: A borrowing collection (`Array<T>`, `LinkedList<T>`, `Set<T>`,
//!   `Stack<T>`, `Queue<T>`, `Dictionary<K, V>`, `SortedDictionary<K, V>`,
//!   `SortedSet<T>`) is sendable iff its element category (spec §41.1) is
//!   sendable-value, `string` or `Type` — copy and shared-immutable slots; for
//!   the maps, the key's and the value's categories both.
//! cites: 4, 41.1, 30.14
//! expect: run
//! output: 7
//! notes: rvm-minimax-F review, batch A (#10982), the element-kind list — the
//!   map arm: both the key's and the value's categories are sendable-value,
//!   so the map is sendable.
module Conf;
import System;
import System.Collections;
public class Chk<T> where T: sendable
  public static method Ok(): int => 7;
end Chk;
public class Program
  public static method Main(): int
    using var d := new Dictionary<int, int>();
    Console.WriteLine(Chk<Dictionary<int, int>>.Ok());
    return 0;
  end Main;
end Program;

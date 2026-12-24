//! case: l4_8602
//! doc: stdlib
//! section: 4
//! title: a borrowing collection over a Type element is sendable
//! rule: A borrowing collection (`Array<T>`, `LinkedList<T>`, `Set<T>`,
//!   `Stack<T>`, `Queue<T>`, `Dictionary<K, V>`, `SortedDictionary<K, V>`,
//!   `SortedSet<T>`) is sendable iff its element category (spec §41.1) is
//!   sendable-value, `string` or `Type` — copy and shared-immutable slots;
//!   for the maps, the key's and the value's categories both. … `string` and
//!   `Type` are sendable
//! cites: 4, 41.1, 30.14
//! expect: run
//! output: 7
//! notes: rvm-minimax-F review, batch A (#10982), the element-kind list. A
//!   `Type` element is a shared-immutable slot: the interned instance is
//!   process-global and every domain already reaches it.
module Conf;
import System;
import System.Collections;
public class Chk<T> where T: sendable
  public static method Ok(): int => 7;
end Chk;
public class Program
  public static method Main(): int
    Console.WriteLine(Chk<Array<Type>>.Ok());
    return 0;
  end Main;
end Program;

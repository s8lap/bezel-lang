//! case: l4_1_9920
//! doc: stdlib
//! section: 4.1
//! title: IsReadOnly is not a member of IReadOnlyCollection<T>
//! rule: `Stack<T>`/`Queue<T>` conform only to `IReadOnlyCollection<T>` (#1354) and have no
//!   `IsReadOnly` member
//! cites: 4.1
//! expect: reject
//! diagnostic: isreadonly
//! issue: 8614
module Conf;

public class Program
  public static method Main()
    var a: Array<int> := [7, 8, 9];
    var c: IReadOnlyCollection<int>? := a;
    Console.WriteLine(c?.IsReadOnly ?? true);
  end Main;
end Program;

//! case: l4_1_9921
//! doc: stdlib
//! section: 4.1
//! title: IsReadOnly is not a member of IReadOnlyList<T>
//! rule: public interface IReadOnlyList<out T>: IReadOnlyCollection<T>
//! cites: 4.1
//! expect: reject
//! diagnostic: isreadonly
//! issue: 8614
module Conf;

public class Program
  public static method Main()
    var a: Array<int> := [7, 8, 9];
    var c: IReadOnlyList<int>? := a;
    Console.WriteLine(c?.IsReadOnly ?? true);
  end Main;
end Program;

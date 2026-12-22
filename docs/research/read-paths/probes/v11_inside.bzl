module P;
public sealed class Line
  public N: int := 1;
end Line;
public sealed class Page
  private owned _l: Line := new Line();
  public method First(): Line => _l;
end Page;
public sealed class Doc
  public owned page: Page? := new Page();
end Doc;
public class Program
  static method W(owned q: Page?) end W;
  public static method Main()
    using var doc := new Doc();
    var line := doc.page!.First();
    var p := move doc.page;
    using var t := Domain.Spawn(W, move p);
    Console.WriteLine(line.N);
  end Main;
end Program;

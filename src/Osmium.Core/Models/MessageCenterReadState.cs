namespace Osmium.Core.Models;

public sealed class MessageCenterReadState
{
    public long SeenThrough { get; set; }
    public long NotifiedThrough { get; set; }
    public long ReadThrough { get; set; }
    public HashSet<long> ReadIds { get; set; } = [];
}

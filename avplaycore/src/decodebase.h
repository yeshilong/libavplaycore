#ifndef MEDIASINKER_H
#define MEDIASINKER_H


class QAVContext;


class DecodeBase
{
public:
    explicit DecodeBase(QAVContext &ctx):m_ctx(ctx){}
    virtual ~DecodeBase();
    virtual void startLoop()=0;
    virtual void closeLoop()=0;
    QAVContext   &m_ctx;

};

#endif // MEDIASINKER_H

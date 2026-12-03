#include "atb_adc_tests.h"
#include "atb_tests.h"
#include <zephyr/sys/printk.h>
static uint32_t last_id;
static void status(const struct atb_adc_status *s){
 printk("ADC state=%u enabled=%u busy=%u id=%u expected=%u completed=%u transmitted=%u error=%u cancel=%u\n",
 s->state,s->enabled,s->busy,s->id,s->expected,s->completed,s->transmitted,s->error,s->cancel_requested);
}
static void config(const struct atb_adc_config *c){
 printk("ADC mascara A0-A5=0x%02x clock=%u divider=/%u bias_buf=%u bias_adc=%u reference=%u SCAL A0-A5=0x%02x timeout=%u ms settle=%u ms\n",
 c->mask,c->clock_source,1u<<c->clock_divider,c->ibias_buf,c->ibias_adc,c->reference,c->scal_mask,c->timeout_ms,c->settle_ms);
 for(unsigned i=0;i<6;i++)printk("A%u AVG=%u\n",i,c->avg[i]);
}
bool atb_adc_test_event(const struct atb_event *e){
 if(e->type==ATB_EVENT_ADC_BLOCK){
  const struct atb_adc_block *b=&e->value.adc_block.block;
  printk("\nADC block id=%u index=%u first=%u count=%u gap=%u duplicate=%u order_error=%u ACKrc=%d\n",b->id,b->index,b->first,b->count,e->value.adc_block.gap,e->value.adc_block.duplicate,e->value.adc_block.out_of_order,e->value.adc_block.ack_error);
  for(unsigned i=0;i<b->count;i++){const struct atb_adc_sample *s=&b->samples[i];
   if(s->status)printk("scan=%u entrada=A%u raw=INVALID status=%u elapsed=%u ms\n",s->scan,s->channel,s->status,s->elapsed_ms);
   else printk("scan=%u entrada=A%u raw=%u status=OK elapsed=%u ms\n",s->scan,s->channel,s->raw,s->elapsed_ms);
  }return true;
 }
 if(e->type==ATB_EVENT_ADC_DONE){const struct atb_adc_done *d=&e->value.adc_done.done;
  printk("\nADC done id=%u outcome=%u error=%u cancelled=%u expected=%u completed=%u transmitted=%u received=%u missing=%u duplicate=%u order_error=%u complete=%u\n",d->id,d->outcome,d->error,d->cancelled,d->expected,d->completed,d->transmitted,e->value.adc_done.received,e->value.adc_done.missing,e->value.adc_done.duplicates,e->value.adc_done.out_of_order,e->value.adc_done.complete);return true;
 }return false;
}
void atb_adc_test_run(unsigned choice){
 struct atb_result r={0};struct atb_adc_status s;struct atb_adc_config c;int rc=0;
 switch(choice){
 case 25:{struct atb_adc_caps caps;rc=atb_adc_get_caps(&caps,&r);if(!rc)printk("ADC v%u channels=%u mask=0x%02x clocks=0x%x dividers=0x%x AVG=0x%x SCAL=0x%x refs=0x%x max_samples=%u max_scans=%u max_job=%u ms timeout=%u..%u ms settle<=%u ms cancel=%u ACK=%u\n",caps.version,caps.channels,caps.mask,caps.clocks,caps.dividers,caps.avg_modes,caps.scal_modes,caps.references,caps.max_samples,caps.max_scans,caps.max_job_ms,caps.min_timeout_ms,caps.max_timeout_ms,caps.max_settle_ms,caps.cancellation,caps.ack_flow);break;}
 case 26:rc=atb_adc_get_config(&c,&r);if(!rc)config(&c);break;
 case 27:
  rc=atb_adc_get_config(&c,&r);if(rc)break;
  c.mask=atb_prompt_number("Mascara entradas A0-A5 (decimal 1..63)",c.mask,63);
  c.clock_source=atb_prompt_number("Clock 0=RC32K 1=HOSC/2/32",c.clock_source,1);
  c.clock_divider=atb_prompt_number("Divisor encoding 0=/1 1=/2 2=/4 3=/8",c.clock_divider,3);
  c.ibias_buf=atb_prompt_number("IBIAS BUF",c.ibias_buf,3);c.ibias_adc=atb_prompt_number("IBIAS ADC",c.ibias_adc,3);
  c.reference=atb_prompt_number("Referencia (0 interna; externa nao suportada)",0,0);
  c.scal_mask=atb_prompt_number("SCAL por entradas A0-A5 (0=IOVCC 1=1V2, decimal)",c.scal_mask,63);
  for(unsigned i=0;i<6;i++){printk("A%u\n",i);c.avg[i]=atb_prompt_number("AVG 0=off 1=4 2=8 3=16",c.avg[i],3);}
  c.timeout_ms=atb_prompt_number("Timeout conversao ms (minimo 10)",c.timeout_ms,200);
  c.settle_ms=atb_prompt_number("Estabilizacao experimental ms",c.settle_ms,20);
  rc=atb_adc_configure(&c,&r);if(!rc)config(&c);break;
 case 28:rc=atb_adc_start(&s,&r);if(!rc)status(&s);break;
 case 29:rc=atb_adc_stop(&s,&r);if(!rc)status(&s);break;
 case 30:{uint8_t ch=atb_prompt_number("Entrada PoodleToy A0-A5 (0..5)",0,5);struct atb_adc_sample v;rc=atb_adc_read(ch,&v,&r);if(!rc)printk("A%u raw=%u status=%u elapsed=%u ms\n",v.channel,v.raw,v.status,v.elapsed_ms);break;}
 case 31:{uint8_t mask=atb_prompt_number("Mascara entradas A0-A5 (decimal)",63,63);uint32_t n=atb_prompt_number("Varreduras (limite tambem por duracao)",10,ADC_MAX_SCANS);bool reverse=atb_prompt_number("Ordem fisica LRADC 0=crescente 1=inversa",0,1);uint32_t expected;
  rc=atb_adc_scan(mask,n,reverse,&last_id,&expected,&r);if(!rc)printk("ADC scan accepted id=%u mask A0-A5=0x%02x count=%u total=%u; eventos processados no menu; 32 cancela\n",last_id,mask,n,expected);break;}
 case 32:rc=atb_adc_get_status(&s,&r);if(!rc){last_id=s.id;rc=atb_adc_cancel(last_id,&s,&r);if(!rc)status(&s);}break;
 case 33:rc=atb_adc_get_status(&s,&r);if(!rc)status(&s);break;
 default:return;
 }
 enum atb_adc_error error;printk("ADC rc=%d",rc);if(atb_adc_result_error(&r,&error))printk(" detail=%u",error);printk("\n");atb_events_pump();
}
